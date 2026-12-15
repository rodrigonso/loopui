mod d3d11;

use naga::back::msl;
use naga::valid::{Capabilities, ValidationFlags, Validator};
use naga::{AddressSpace, ImageClass, ShaderStage, TypeInner};
use std::{
    env,
    error::Error,
    fs,
    path::{Path, PathBuf},
};

fn translate(
    module: &mut naga::Module,
    info: &naga::valid::ModuleInfo,
    target: &str,
) -> Result<String, Box<dyn Error>> {
    for entry in &module.entry_points {
        if entry.stage == ShaderStage::Compute && entry.workgroup_size != [16, 16, 1] {
            return Err("expected a 16x16 compute kernel".into());
        }
    }
    for (_, var) in module.global_variables.iter() {
        let key = var.binding.ok_or("unbound resource")?;
        let ty = &module.types[var.ty].inner;
        let valid = match (key.group, key.binding) {
            (0 | 1, 0) => var.space == AddressSpace::Uniform,
            (1, 4) => {
                matches!(var.space, AddressSpace::Storage { access } if access == naga::StorageAccess::LOAD)
            }
            (0, 1) | (2, 0..=3) => matches!(
                ty,
                TypeInner::Image {
                    class: ImageClass::Sampled { .. },
                    ..
                }
            ),
            (0, 2) => matches!(
                ty,
                TypeInner::Image {
                    class: ImageClass::Storage { .. },
                    ..
                }
            ),
            (0, 3) | (3, 0..=3) => matches!(ty, TypeInner::Sampler { comparison: false }),
            _ => false,
        };
        if !valid {
            return Err(format!("unsupported resource at {key:?}: {ty:?}").into());
        }
    }
    let (code, names) = match target {
        "hlsl" => d3d11::write(module, info)?,
        "metal" => {
            let [entry] = module.entry_points.as_slice() else {
                return Err("expected one Metal entry point per AIR file".into());
            };
            // Shared helpers in separate AIR files link into one metallib.
            for (_, function) in module.functions.iter_mut() {
                if let Some(name) = &mut function.name {
                    *name = format!("{}_{name}", entry.name);
                }
            }
            let mut options = msl::Options {
                lang_version: (2, 3),
                fake_missing_bindings: false,
                ..Default::default()
            };
            let slots = options
                .per_entry_point_map
                .entry(entry.name.clone())
                .or_default();
            for (_, var) in module.global_variables.iter() {
                let key = var.binding.as_ref().ok_or("unbound resource")?;
                let slot = slots.resources.entry(*key).or_default();
                match (key.group, key.binding) {
                    (0, 0) => slot.buffer = Some(0),
                    (0, 1) => slot.texture = Some(0),
                    (0, 2) => slot.texture = Some(1),
                    (0, 3) => slot.sampler = Some(msl::BindSamplerTarget::Resource(0)),
                    (1, 0) => slot.buffer = Some(2),
                    (1, 4) => {
                        slot.buffer = Some(3);
                        slots.sizes_buffer = Some(4);
                    }
                    (2, n @ 0..=3) => slot.texture = Some(n as u8),
                    (3, n @ 0..=3) => {
                        slot.sampler = Some(msl::BindSamplerTarget::Resource(n as u8))
                    }
                    _ => return Err(format!("unmapped Metal binding: {key:?}").into()),
                }
            }
            let (code, reflection) =
                msl::write_string(module, info, &options, &Default::default())?;
            (
                code,
                reflection
                    .entry_point_names
                    .into_iter()
                    .collect::<Result<Vec<_>, _>>()?,
            )
        }
        _ => return Err("expected .hlsl or .metal output".into()),
    };
    if !names.iter().eq(module.entry_points.iter().map(|e| &e.name)) {
        return Err(format!("unexpected entry points: {names:?}").into());
    }
    Ok(code)
}

fn compile(input: &Path, extra: &[PathBuf], target: &str) -> Result<String, Box<dyn Error>> {
    let mut source = fs::read_to_string(input)?;
    source.push('\n');
    for path in extra {
        if path.extension().is_some_and(|e| e == "wgsl") {
            source.push_str(&fs::read_to_string(path)?);
            source.push('\n');
            continue;
        }
        if !path.ends_with("shader_abi.h") {
            return Err(format!("unexpected shader input: {}", path.display()).into());
        }
        for line in fs::read_to_string(path)?.lines().map(str::trim) {
            let (declaration, ty) = if let Some(s) = line.strip_prefix("LOOPUI_ABI_CONST(LoopUI") {
                (s, "u32")
            } else if let Some(s) = line.strip_prefix("LOOPUI_ABI_CONSTF(LoopUI") {
                (s, "f32")
            } else {
                continue;
            };
            let (name, value) = declaration
                .strip_suffix(");")
                .and_then(|s| s.split_once(','))
                .ok_or("invalid shader ABI constant")?;
            source.push_str(&format!("const {name}: {ty} ={value};\n"));
        }
    }
    translate_source(&source, target)
}

fn translate_source(source: &str, target: &str) -> Result<String, Box<dyn Error>> {
    let mut module = naga::front::wgsl::parse_str(source).map_err(|e| e.emit_to_string(source))?;
    let caps = Capabilities::CLIP_DISTANCES | Capabilities::DUAL_SOURCE_BLENDING;
    let info = Validator::new(ValidationFlags::all(), caps)
        .validate(&module)
        .map_err(|e| e.emit_to_string(source))?;
    translate(&mut module, &info, target)
}

fn main() -> Result<(), Box<dyn Error>> {
    let args: Vec<PathBuf> = env::args_os().skip(1).map(PathBuf::from).collect();
    let [input, output, extra @ ..] = args.as_slice() else {
        return Err(
            "usage: loopui-naga INPUT.wgsl OUTPUT.{hlsl,metal} [shader_abi.h] [MODULE.wgsl ...]"
                .into(),
        );
    };
    let target = output
        .extension()
        .and_then(|s| s.to_str())
        .ok_or("missing output extension")?;
    let code = compile(input, extra, target)?;
    fs::write(output, code)?;
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    fn shader(target: &str, entry: &str, modules: &[&str]) -> String {
        let renderer = Path::new(env!("CARGO_MANIFEST_DIR")).join("../../loopui/platform/renderer");
        let file = |name: &str| renderer.join("shaders").join(format!("{name}.wgsl"));
        let mut includes = vec![renderer.join("internal/shader_abi.h")];
        includes.extend(modules.iter().map(|name| file(name)));
        compile(&file(entry), &includes, target).unwrap()
    }

    #[test]
    fn path_retains_hardware_clipping_on_both_backends() {
        let modules = ["clip", "clip_vertex", "vertex"];
        let hlsl = shader("hlsl", "path_vs", &modules);
        assert!(hlsl.contains("SV_ClipDistance"));
        assert!(hlsl.contains("StructuredBuffer<Clip> clips : register(t4)"));
        let metal = shader("metal", "path_vs", &modules);
        assert!(metal.contains("[[clip_distance]] [4]"));
        assert!(metal.contains("clips [[buffer(3)]]"));
    }

    #[test]
    fn quad_outputs_match_the_platform_blend_states() {
        let modules = ["clip", "box", "coverage", "quad_ps", "quad_fragment"];
        let hlsl = shader("hlsl", "quad_dwrite", &modules);
        assert!(hlsl.contains("SV_Target1"));
        assert!(hlsl.contains("register(s3)"));
        assert!(!hlsl.contains("SamplerHeap"));
        assert!(!hlsl.contains("ByteAddressBuffer"));
        let metal = shader("metal", "quad_coretext", &modules);
        assert!(metal.contains("[[color(0)]]"));
        assert!(!metal.contains("[[color(1)]]"));
    }

    #[test]
    fn compute_bindings_are_native_slots_not_descriptor_heaps() {
        let hlsl = shader("hlsl", "kawase_blur_cs", &[]);
        assert!(hlsl.contains("register(s0)"));
        assert!(!hlsl.contains("space0"));
        for entry in ["kawase_blur_cs", "downscale_cs", "compose_cs"] {
            let metal = shader("metal", entry, &[]);
            assert!(metal.contains("[[texture(0)]]"));
            assert!(metal.contains("[[texture(1)]]"));
        }
    }

    #[test]
    fn rejects_clip_math_that_a_structured_lookup_would_discard() {
        let source = include_str!("../../../loopui/platform/renderer/shaders/clip.wgsl")
            .replace("clips[clip_index]", "clips[clip_index + 1u]");
        let error = translate_source(&source, "hlsl").unwrap_err();
        assert!(error.to_string().contains("load_clip must return"));
    }

    #[test]
    fn rejects_a_sampler_in_a_texture_slot() {
        let source = "@group(2) @binding(0) var wrong: sampler;";
        for target in ["hlsl", "metal"] {
            let error = translate_source(source, target).unwrap_err();
            assert!(error.to_string().contains("unsupported resource"));
        }
    }
}
