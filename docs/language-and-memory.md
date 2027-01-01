# Language and memory

Framework code uses LoopUI's own containers, strings and arenas instead of the C++ standard library, and
never `new` or `delete`.

## Strings

Text is UTF-16: `SChar` is `char16_t`. Write literals with `S("...")`. Files, JSON and HTTP bodies are
UTF-8; convert them with `SStr_FromUtf8` and `SStr_ToUtf8`.

| Type | Use for |
|---|---|
| `SString` | Text you own, allocated in an arena. `SString_Literal(arena, S("..."))` takes only a literal; `SString_FromCStr(arena, text)` copies a `const SChar*`. |
| `const SChar*` with `SStr_*` | Borrowed text: `SStr_Length`, `SStr_Compare`, `SStr_Copy`, `SStr_Append`, `SStr_Format` |

`SString_MakeGrowable` makes a string whose data never moves as it grows.

`SStr_Format` and the `S("...")` forms of `Log` check their arguments. A mismatch fails in Debug and is
marked in the text in Release.

| Conversion | Takes |
|---|---|
| `%s` | `const SChar*`. For an `SString`, pass `SString_Cstr(s)`. |
| `%hs` | A UTF-8 `const char*` |
| `%d` `%u` `%x` | An `int`, `u32` or smaller |
| `%lld` `%llu` `%zu` | `i64`, `u64`, `size_t` |
| `%f` `%g` | A `float` or `double` |

Define `LOOPUI_NO_SHORT_NAMES` to drop the global `S`, `byte`, `PI`, `min`, `max` and `clamp`, and use
`LOOPUI_S("...")` instead.

## Memory

| Arena | Lasts | Use for |
|---|---|---|
| Permanent, passed to `App::Initialize` | Until shutdown | Settings, state and anything a task or callback keeps |
| Frame, `UI::GetArena()` | Until the next frame | Temporary strings and per-frame data |

[Keeping a frame pointer](architecture.md#frame-memory) is the most common mistake with it.

An `SArena` reserves address space and commits memory as it is used. Use one from a single thread at a
time.

| Call | Use it to |
|---|---|
| `SArena_Create({ .Name = "..." })`, `SArena_Release` | Make and free an arena. It reserves 1 GB unless you set `.Reserve`. The name must outlive it. |
| `SArena_Push<T>`, `SArena_PushArray<T>` | Allocate initialised values |
| `SArena_PushCopy<T>` | Copy an array |
| `SArena_PushArrayRaw<T>`, `SArena_AllocRaw` | Allocate memory you overwrite at once |
| `SArena_BeginTemp`, `SArena_EndTemp` | Free everything allocated in between |
| `SArena_BeginScratch(outArena)`, `SArena_EndScratch` | Borrow a scratch arena. Pass the arena your results go to, so you never get the same one. |
| `SArena_Extend` | Resize the most recent allocation in place |
| `SArena_BeginWrite`, `SArena_EndWrite` | Write a block of unknown length |
| `SArena_Reset`, `SArena_Trim` | Empty an arena; give back unused memory |

| Container | Notes |
|---|---|
| `SArray` | Growing it can move the data and makes copies of the handle stale. `SArray_MakeOwned` grows in place; free it with `SArray_ReleaseOwned`. `SArray_SwapRemove` changes the order. |
| `SSparseSet` | Values never move with `SSparseSet_Make`; free it with `SSparseSet_Release` |
| `SPool` | Same-sized objects that come and go. `SPool_Alloc` returns zeroed memory. Single-threaded. |

Keep app state in the app, keyed by your model's ids, not on UI elements.

`loopui/loopui.h` includes no OS headers. Include them yourself where you need them.

## Geometry

`loopui/core/types/basictypes.h` has every point, size and rectangle type. The namespace says which pixels it counts:

| Namespace | Counts | Types |
|---|---|---|
| `Logical` | Design pixels, the same at every display scale | `Point`, `Size`, `Rect`, `Edges`, `Corners`, `Inset` |
| `Physical` | Device pixels | The same, plus `RectF`, `Offset` and `Transform` |

- **Convert only with `ToPhysical` and `ToLogical`.** They are the one place a design value is rounded. Mixing
  the two kinds of edges, corners, insets or rectangles doesn't compile.
- **Take and return widths and heights as a `UI::Size`**, which carries its unit. That covers controls, panels, rows,
  columns and tabs. Gaps, padding, borders, indents, radii, and font and icon sizes are plain logical numbers.
- Name a plain number after its unit if the type can't say it and the context doesn't.
- `RoundToPixel` is for positions computed in physical pixels, such as a slider's thumb.

See [Logical and physical pixels](ui.md#logical-and-physical-pixels) for where each is used.

## Naming

| Kind | Convention | Examples |
|---|---|---|
| Types | `S` prefix, except [geometry](#geometry) | `SString`, `SArray<T>`, `SLock` |
| Operations on a type | `SType_Verb` | `SStr_Length`, `SArray_Push` |
| Standalone operations | `SVerb` | `SLockAcquire`, `SAtomicLoad` |
| Macros | `S_` prefix | `S_FAIL_IF`, `S_FORCEINLINE` |
| Subsystems | A namespace | `UI::Input`, `Icons`, `Time`, `Log` |

- Don't repeat the namespace in a name: `Host::Config`, `Json::Value`.
- Keep a subsystem's state private behind functions.
- Put file-private symbols in anonymous namespaces. Use `Internal` only for contracts shared between
  source files.
- UI names follow the [component contract](composition.md).
