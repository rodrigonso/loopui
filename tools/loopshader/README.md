# LoopShader

A standalone C++20 library and command-line tool for translating a **subset** of
WGSL directly to Shader Model 5 HLSL or Metal Shading Language (MSL). It needs
only the standard library and CMake 3.25+. It does not compile GPU bytecode or
implement full WebGPU validation.

```sh
cmake -S tools/loopshader -B build/loopshader -G Ninja
cmake --build build/loopshader
ctest --test-dir build/loopshader --output-on-failure
build/loopshader/loopshader tint.wgsl common.wgsl --target hlsl -o tint.hlsl --bind 1:2=0
build/loopshader/loopshader tint.wgsl common.wgsl --target msl -o tint.metal --bind 1:2=3
```

Inputs form one module. Declarations can reference functions and structures in
other input files. Both targets validate the full module but omit unused structures,
helpers, constants and resource bindings. Diagnostics use the original `filename:line:column`. In C++ link
`loopshader_lib`, include `loopshader.h` and call `LoopShader::CompileHlsl(sources, bindings)`
or `LoopShader::CompileMsl(sources, bindings)`. The result contains generated `code`
or an `error`. No framework headers are required.

For [LoopUI app shaders](../../docs/ui.md#app-shaders), `loopui_add_shader` invokes
`--app Name --header PATH` with the app source first, followed by the shared fragment
and clipping modules. `CompileAppShader` generates the entry point, fixed resource
bindings and C++ `header`. Numeric fields occupy separate 16-byte uniform slots;
texture handles are not part of the uniform data.

## Language subset

- ASCII identifiers, decimal and hexadecimal integers, decimal floats, line and
  nested block comments. Scalars `bool`, `i32`, `u32`, `f32`, numeric vector
  shorthands `vec2f` through `vec4u`, swizzles, flat structures and constructors.
- Module constants, functions, typed parameters, local `let` and `var`, simple
  local assignment, arithmetic compound assignment, integer increment/decrement,
  `if`/`else`, `while`, `return`, arithmetic, comparisons, bitwise and logical operators.
  `&&` and `||` short-circuit, while `select` evaluates both values in source order,
  including calls to helpers that write textures.
- Unsuffixed integers can take their type from a surrounding `i32`, `u32` or `f32`
  expression. For example, `x * 2` works with an `f32` parameter, but `x * 2i`
  requires an explicit conversion. Untyped integer locals default to `i32`.
  The compiler checks numeric literal ranges and statically known integer indices
  into vectors and four-element arrays.
- `abs`, `all`, `any`, `ceil`, `clamp`, `cos`, `dot`, `exp`, `length`, `max`,
  `min`, `mix`, `saturate`, `select`, `sin`, `smoothstep`.
- Vertex, fragment and compute stages, `@location`, flat interpolation, position,
  global invocation ID, four clip distances via `alias ... = array<f32, 4>`,
  dual-source blending and literal workgroup dimensions.
- Uniform structures, read-only storage arrays of structures, `texture_2d<f32>`,
  write-only `rgba16float` storage textures, samplers, `textureDimensions`,
  `textureSample`, `textureSampleLevel`, `textureLoad` and `textureStore`.
  `textureSample` requires a fragment entry point; use `textureSampleLevel` for
  explicit LOD in other stages. Vertex shaders cannot use `textureStore`.
  These restrictions also apply through helper calls.
  Buffer layouts must agree between WGSL and the selected target. In particular,
  a Metal `float3` occupies four words, unlike WGSL's three. Use `vec4f` or
  scalar fields where layout would differ.

Each resource defaults to its binding number. Remap collisions across groups
with `--bind GROUP:BINDING=SLOT`. HLSL uses `b`, `s`, `t` and `u` register
classes. SM5 has no register spaces. Vertex inputs and varyings use `LOCn`; keep
shared varyings in matching declaration order across stages. The emitter places
vertex-only clip distances last to preserve FXC register packing.

Metal uses separate buffer, texture and sampler slots. Uniform and storage buffers
share one slot space, as do sampled and writable textures. Reserve vertex stream
slots when binding buffers. Entry points receive only the resources they use,
including uses in helpers. Storage arrays are direct device pointers; the caller
must guarantee valid indices. Compute workgroup sizes set the maximum thread
count; the Metal host selects the dispatch dimensions.

Matrices, nested structures, general arrays, pointers, atomics, workgroup memory,
subgroups and the full WGSL overload and abstract-number rules are outside this
subset. Use the platform compiler to check generated code and stage linkage.
