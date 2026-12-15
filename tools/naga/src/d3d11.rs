use naga::back::hlsl;
use naga::{Binding, BuiltIn, Expression, Module, ShaderStage, TypeInner};
use proc_macro2::{Delimiter, TokenStream, TokenTree};
use std::{collections::BTreeMap, error::Error, fmt::Write};

// WGSL uses an array for the four planes. FXC requires a single float4
// SV_ClipDistance. Keep the builtin so Naga sorts it after SV_Position.
fn pack_clip_distances(module: &mut Module) -> Result<(), Box<dyn Error>> {
    for entry in &module.entry_points {
        if entry.stage != ShaderStage::Vertex {
            continue;
        }
        let output = entry
            .function
            .result
            .as_ref()
            .ok_or("missing vertex output")?;
        let TypeInner::Struct { members, .. } = &module.types[output.ty].inner else {
            return Err("expected vertex output struct".into());
        };
        let clip = members
            .iter()
            .find(|m| m.binding == Some(Binding::BuiltIn(BuiltIn::ClipDistances)))
            .ok_or("missing hardware clip distances")?;
        let mut ty = module.types[clip.ty].clone();
        if !matches!(ty.inner, TypeInner::Array { size: naga::ArraySize::Constant(n), stride: 4, .. } if n.get() == 4)
        {
            return Err("expected four clip planes".into());
        }
        ty.name = Some("ClipDistances".into());
        ty.inner = TypeInner::Vector {
            size: naga::VectorSize::Quad,
            scalar: naga::Scalar::F32,
        };
        module.types.replace(clip.ty, ty);
    }
    Ok(())
}

// Only a direct array lookup can be specialized as a structured SRV load.
// Never discard calculations added to the WGSL accessor.
fn check_clip_access(
    module: &Module,
    clips: naga::Handle<naga::GlobalVariable>,
) -> Result<(), Box<dyn Error>> {
    let TypeInner::Array {
        base, stride: 64, ..
    } = module.types[module.global_variables[clips].ty].inner
    else {
        return Err("expected 64-byte clip records".into());
    };
    let (_, f) = module
        .functions
        .iter()
        .find(|(_, f)| f.name.as_deref() == Some("load_clip"))
        .ok_or("missing clip accessor")?;
    let invalid = "load_clip must return clips[index] directly";
    let [naga::Statement::Emit(_), naga::Statement::Return {
        value: Some(result),
    }] = &f.body[..]
    else {
        return Err(invalid.into());
    };
    let expr = &f.expressions;
    let Expression::Load { pointer } = expr[*result] else {
        return Err(invalid.into());
    };
    let Expression::Access { base: array, index } = expr[pointer] else {
        return Err(invalid.into());
    };
    if !matches!(expr[array], Expression::GlobalVariable(h) if h == clips)
        || !matches!(expr[index], Expression::FunctionArgument(0))
        || f.arguments.len() != 1
        || f.result.as_ref().is_none_or(|r| r.ty != base)
    {
        return Err(invalid.into());
    }
    Ok(())
}

#[derive(Default)]
struct Bindings {
    samplers: BTreeMap<String, u32>,
    clips: bool,
}

impl Bindings {
    // Naga targets D3D12 heaps and raw storage. Link only top-level resource
    // declarations and the verified accessor. Groups are opaque: no matching
    // generated load expressions, temporaries, heap names or whitespace.
    fn link(mut self, code: &str) -> Result<String, Box<dyn Error>> {
        let tokens = code.parse::<TokenStream>()?;
        let mut result = String::with_capacity(code.len());
        let mut start = 0;
        let mut decl = Vec::new();
        let mut accessor = self.clips;
        let mut heap = !self.samplers.is_empty();
        let mut comparison_heap = heap;
        let mut indices = heap;
        for token in tokens {
            let end = token.span().byte_range().end;
            let boundary = match &token {
                TokenTree::Punct(p) => p.as_char() == ';',
                TokenTree::Group(g) => g.delimiter() == Delimiter::Brace,
                TokenTree::Ident(id) => {
                    if decl.len() < 4 {
                        decl.push(id.to_string());
                    }
                    false
                }
                _ => false,
            };
            if !boundary {
                continue;
            }
            let names: Vec<_> = decl.iter().map(String::as_str).collect();
            match names.as_slice() {
                ["SamplerState", _, "register"] if heap => heap = false,
                ["SamplerComparisonState", _, "register"] if comparison_heap => {
                    comparison_heap = false
                }
                ["StructuredBuffer", "uint", _, "register"] if indices => indices = false,
                ["static", "const", "SamplerState", name] => {
                    let slot = self.samplers.remove(*name).ok_or("unmapped sampler")?;
                    writeln!(result, "\nSamplerState {name} : register(s{slot});")?;
                }
                ["ByteAddressBuffer", "clips", "register"] if self.clips => {
                    writeln!(result, "\nStructuredBuffer<Clip> clips : register(t4);")?;
                    self.clips = false;
                }
                ["Clip", "load_clip"] if accessor => {
                    writeln!(result, "\nClip load_clip(uint i) {{ return clips[i]; }}")?;
                    accessor = false;
                }
                _ => result.push_str(&code[start..end]),
            }
            decl.clear();
            start = end;
        }
        if self.clips || accessor || heap || comparison_heap || indices || !self.samplers.is_empty()
        {
            return Err("incomplete D3D11 resource bindings".into());
        }
        result.push_str(&code[start..]);
        Ok(result)
    }
}

pub fn write(
    module: &mut Module,
    info: &naga::valid::ModuleInfo,
) -> Result<(String, Vec<String>), Box<dyn Error>> {
    pack_clip_distances(module)?;
    let mut bindings = Bindings::default();
    let mut options = hlsl::Options {
        shader_model: hlsl::ShaderModel::V5_0,
        fake_missing_bindings: false,
        force_loop_bounding: false,
        ..Default::default()
    };
    let mut clip_buffer = None;
    for (handle, var) in module.global_variables.iter_mut() {
        let key = var.binding.ok_or("unbound resource")?;
        let register = match (key.group, key.binding) {
            (0, 0..=3) | (1, 0) => 0,
            (1, 4) => {
                clip_buffer = Some(handle);
                bindings.clips = true;
                4
            }
            (2 | 3, n @ 0..=3) => n,
            _ => return Err(format!("unmapped D3D11 binding: {key:?}").into()),
        };
        if matches!(module.types[var.ty].inner, TypeInner::Sampler { .. }) {
            let name = format!("loopui_s{register}_state");
            var.name = Some(name.clone());
            if bindings.samplers.insert(name, register).is_some() {
                return Err(format!("duplicate sampler register s{register}").into());
            }
            options
                .sampler_buffer_binding_map
                .entry(hlsl::SamplerIndexBufferKey { group: key.group })
                .or_default();
        }
        options.binding_map.insert(
            key,
            hlsl::BindTarget {
                register,
                ..Default::default()
            },
        );
    }
    if let Some(handle) = clip_buffer {
        check_clip_access(module, handle)?;
    }
    let mut code = String::new();
    let reflection =
        hlsl::Writer::new(&mut code, &options, &Default::default()).write(module, info, None)?;
    let names = reflection
        .entry_point_names
        .into_iter()
        .collect::<Result<Vec<_>, _>>()?;
    Ok((bindings.link(&code)?, names))
}
