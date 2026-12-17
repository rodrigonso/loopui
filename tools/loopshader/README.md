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

For [LoopUI app shaders](../../docs/ui.md#app-shaders), `--app Name --header PATH`
generates the entry point, bindings and C++ header. List the main file and modules
before `--framework` and the framework sources. `CompileAppShader` takes the app file
count as its fourth argument (default 1). Settings have 253 16-byte slots: one per
scalar, vector or matrix column, repeated per array element. Textures are separate.

## Language subset

- ASCII identifiers, decimal and hexadecimal integers, decimal floats, line and
  nested block comments. Scalars `bool`, `i32`, `u32`, `f32`, two- through four-lane
  vectors (`vec3<f32>` or `vec3f`), swizzles, flat structures and constructors.
- Column-major `f32` matrices with 2 to 4 columns and rows (`mat2x3f`, `m[column][row]`):
  addition, subtraction, products, `transpose` and square-matrix `determinant`.
- Fixed arrays of scalars, vectors or matrices with positive decimal literal lengths
  (`array<vec3f, 4>`). Arrays and matrices support aliases, zero construction and indexing.
- Module constants, functions, typed parameters, local `let` and `var`, compound
  assignment and integer increment/decrement. Fields and single vector components
  are writable on mutable locals; multi-component swizzles are read-only.
- `if`/`else`, `while`, `for`, `break`, `continue`, `return` and integer `switch`
  (constant cases, required `default`, no fallthrough). Arithmetic, comparisons,
  bitwise and logical operators. `&&` and `||` short-circuit; `select` evaluates
  both values in source order.
- Unsuffixed integers can take their type from a surrounding `i32`, `u32` or `f32`
  expression. For example, `x * 2` works with an `f32` parameter, but `x * 2i`
  requires an explicit conversion. Untyped integer locals default to `i32`.
  The compiler checks numeric literal ranges and statically known integer indices
  into vectors, matrices and fixed arrays. `bitcast<T>` reinterprets numeric
  scalars and vectors of equal width.
- Math: `abs`, `acos`, `asin`, `atan2`, `ceil`, `clamp`, `cos`, `exp`, `exp2`,
  `floor`, `fract`, `inverseSqrt`, `log`, `max`, `min`, `pow`, `round`, `saturate`,
  `sign`, `sin`, `sqrt`, `tan`, `trunc`.
- Geometry and selection: `all`, `any`, `cross`, `distance`, `dot`, `length`, `mix`,
  `normalize`, `reflect`, `refract`, `select`, `smoothstep`, `step`.
- Vertex, fragment and compute stages, `@location`, flat interpolation, position,
  global invocation ID, four clip distances via `alias ... = array<f32, 4>`,
  dual-source blending and literal workgroup dimensions.
- Uniform structures, read-only storage arrays of structures, `texture_2d<f32>`,
  write-only `rgba16float` storage textures, samplers, `textureDimensions`,
  `textureSample`, `textureSampleLevel`, `textureLoad` and `textureStore`.
- Fragment only, including through helpers: `discard`, `dpdx`, `dpdy`, `fwidth`
  and `textureSample`. Keep derivatives and implicit LOD sampling in uniform
  control flow; LoopShader checks only the stage. Vertex shaders cannot use `textureStore`.
- Raw buffer members must be numeric scalars or vectors with matching target layouts.
  Metal `float3` occupies four words, unlike WGSL's three. Use `vec4f` or scalars instead.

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

Nested structures and arrays, pointers, atomics, workgroup memory,
subgroups and the full WGSL overload and abstract-number rules are outside this
subset. Use the platform compiler to check generated code and stage linkage.
