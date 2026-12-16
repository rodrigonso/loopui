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
`--app Name --header PATH` with the main source first, optional `MODULES` files, then
`--framework` and the framework sources. `CompileAppShader` takes the number of app files
(default one) as its fourth argument. All app files share the same restrictions on resources
and entry points; only the first can define `shade`. The compiler generates the entry point, fixed resource
bindings and C++ `header`. Scalars, vectors and matrix columns each occupy one
16-byte uniform slot, repeated per array element (253 slots total for settings).
The wrapper reconstructs aggregates in WGSL. Texture handles are separate.
Shader names, settings fields and texture arguments become C++ identifiers;
LoopShader rejects C++ keywords and reserved names before writing the header.

## Language subset

- ASCII identifiers, decimal and hexadecimal integers, decimal floats, line and
  nested block comments. Scalars `bool`, `i32`, `u32`, `f32`, two- through four-lane
  vectors (`vec3<f32>` or `vec3f`), swizzles, flat structures and constructors.
- `f32` matrices with two to four columns and rows (`mat2x3f` or `mat2x3<f32>`).
  Construct from columns or column-ordered scalars. `m[c][r]` selects a component.
  Supports addition, subtraction, scalar and matrix/vector products, `transpose`
  and square-matrix `determinant`.
- Fixed-size arrays of scalars, vectors or matrices with positive decimal literal
  lengths, e.g. `array<f32, 3>(0.25, 0.5, 0.25)`. Arrays and matrices support aliases,
  zero construction, indexing and passing or returning by value. An array can
  use a matrix alias declared in another module, e.g. `array<Transform, 2>`.
- Module constants, functions, typed parameters, local `let` and `var`, arithmetic
  compound assignment and integer increment/decrement. Mutable locals support writes
  to fields and single vector components (`color.r = 1;`, `color[i] += gain;`).
  Multi-component swizzles such as `color.rgb` are read-only.
- `if`/`else`, `while`, `for`, `break`, `continue`, `return`, arithmetic, comparisons,
  bitwise and logical operators. `continue` in a `for` loop runs the update before
  retesting the condition. Variables declared in the initializer are loop-local.
  `&&` and `||` short-circuit, while `select` evaluates both values in source order,
  including calls to helpers that write textures or discard fragments.
- Integer `switch` with constant case selectors, including `case 1, 2: { ... }`,
  and a required `default`. Cases never implicitly fall through. `break` exits
  the nearest loop or switch; `continue` targets the nearest loop. `discard;`
  is restricted to fragment stages, including through helper calls.
- Unsuffixed integers can take their type from a surrounding `i32`, `u32` or `f32`
  expression. For example, `x * 2` works with an `f32` parameter, but `x * 2i`
  requires an explicit conversion. Untyped integer locals default to `i32`.
  The compiler checks numeric literal ranges and statically known integer indices
  into vectors, matrices and fixed arrays.
- Math: `abs`, `acos`, `asin`, `atan2`, `ceil`, `clamp`, `cos`, `exp`, `exp2`,
  `floor`, `fract`, `inverseSqrt`, `log`, `max`, `min`, `pow`, `round`, `saturate`,
  `sign`, `sin`, `sqrt`, `tan`, `trunc`.
- Geometry and selection: `all`, `any`, `cross`, `distance`, `dot`, `length`, `mix`,
  `normalize`, `reflect`, `refract`, `select`, `smoothstep`, `step`.
- Fragment derivatives: `dpdx`, `dpdy`, `fwidth`. For example, `fwidth(d)` estimates
  the change in a signed distance across a pixel for antialiasing.
- Vertex, fragment and compute stages, `@location`, flat interpolation, position,
  global invocation ID, four clip distances via `alias ... = array<f32, 4>`,
  dual-source blending and literal workgroup dimensions.
- Uniform structures, read-only storage arrays of structures, `texture_2d<f32>`,
  write-only `rgba16float` storage textures, samplers, `textureDimensions`,
  `textureSample`, `textureSampleLevel`, `textureLoad` and `textureStore`.
  Derivatives and `textureSample` require a fragment entry point, even through
  helper calls. Keep them in uniform control flow; LoopShader checks the stage,
  not uniformity. Use `textureSampleLevel` for explicit LOD in other stages.
  Vertex shaders cannot use `textureStore`, including through helpers.
  Raw buffer members are restricted to numeric scalars and vectors; use generated
  app settings for matrix and array parameters. Buffer layouts must agree between
  WGSL and the selected target. In particular,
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

Nested structures and arrays, pointers, atomics, workgroup memory,
subgroups and the full WGSL overload and abstract-number rules are outside this
subset. Use the platform compiler to check generated code and stage linkage.
