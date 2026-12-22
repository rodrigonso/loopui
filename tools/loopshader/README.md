# LoopShader

Translates a subset of WGSL to Shader Model 5 HLSL or Metal Shading Language. It is a standalone C++20
library and command-line tool. It doesn't compile GPU bytecode.

```sh
cmake -S tools/loopshader -B build/loopshader -G Ninja
cmake --build build/loopshader
ctest --test-dir build/loopshader --output-on-failure
build/loopshader/loopshader tint.wgsl common.wgsl --target hlsl -o tint.hlsl --bind 1:2=0
```

- The input files form one module. Unused declarations are checked but left out of the output.
- `--target` is `hlsl` or `msl`.
- `--bind GROUP:BINDING=SLOT` remaps a resource. Each one defaults to its binding number.
- `--app Name --header PATH` makes a [LoopUI app shader](../../docs/ui.md#app-shaders) and its C++ header.
  List your files before `--framework` and the framework's.
- From C++, link `loopshader_lib` and call `LoopShader::CompileHlsl` or `CompileMsl` in `loopshader.h`.

## Language subset

- **Types:** `bool`, `i32`, `u32`, `f32`, vectors, `f32` matrices, flat structures and fixed arrays of
  scalars, vectors or matrices, with aliases and constructors.
- **Declarations:** module constants, functions, `let` and `var`. Fields and single vector components
  can be assigned; multi-component swizzles are read-only.
- **Statements:** `if`, `while`, `for`, `break`, `continue`, `return` and integer `switch` with a
  `default`.
- **Numbers:** an unsuffixed integer takes its type from the expression around it: `x * 2` works with an
  `f32`, but `x * 2i` needs a conversion. `bitcast<T>` works between equal widths.
- **Math:** `abs`, `acos`, `asin`, `atan2`, `ceil`, `clamp`, `cos`, `determinant`, `exp`, `exp2`, `floor`,
  `fract`, `inverseSqrt`, `log`, `max`, `min`, `pow`, `round`, `saturate`, `sign`, `sin`, `sqrt`, `tan`,
  `transpose`, `trunc`.
- **Geometry and selection:** `all`, `any`, `cross`, `distance`, `dot`, `length`, `mix`, `normalize`,
  `reflect`, `refract`, `select`, `smoothstep`, `step`.
- **Stages:** vertex, fragment and compute, with `@location`, flat interpolation, position, global
  invocation id, clip distances and dual-source blending.
- **Resources:** uniform structures, read-only storage arrays, `texture_2d<f32>`, write-only
  `rgba16float` storage textures and samplers, with `textureDimensions`, `textureSample`,
  `textureSampleLevel`, `textureLoad` and `textureStore`.
- **Fragment only:** `discard`, `dpdx`, `dpdy`, `fwidth` and `textureSample`. Keep them in uniform control
  flow; LoopShader checks only the stage.

Not supported: nested structures and arrays, pointers, atomics, workgroup memory and subgroups.

## Bindings

- Keep varyings in the same order in both stages.
- Use `vec4f` or scalars in raw buffers, not `vec3f`: Metal's `float3` takes four words.
- On Metal, uniform and storage buffers share one set of slots with the vertex streams, and sampled and
  writable textures share another.
- Metal storage indices aren't checked, and the host sets the compute dispatch size.
