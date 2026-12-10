# Language and memory

Use LoopUI's containers, algorithms and memory primitives in framework code rather than
introducing C++ standard-library dependencies. Use `SArray`, `SSparseSet`, `SString` and `SArena`
for their corresponding ownership and storage needs.

## Strings

LoopUI uses **`SChar`** — `char16_t`, UTF-16 — as its character type, not `wchar_t`. Write
literals with the **`S("...")`** macro (or **`LOOPUI_S("...")`** if you define
`LOOPUI_NO_SHORT_NAMES` to keep the global namespace free of `S`, `byte`, `PI`, `min`, `max`,
and `clamp` when embedding LoopUI alongside `using namespace std;`):

```cpp
config.AppName = S("MyApp");
UI::Text(S("greeting"), SString_Literal(UI::GetArena(), S("Hello!")));
```

Two forms exist, and the difference is ownership:

| | Use for | Header |
|---|---|---|
| `SString` | Framework-owned, arena-allocated, mutable (text buffers, labels) | `core/types/sstring.h` |
| `SStr_*` | Operations on borrowed `const SChar*` C-strings | `core/types/schar.h` |

`SStr_*` replaces the wide CRT: `SStr_Length`, `SStr_Compare`, `SStr_Copy`, `SStr_Append`,
`SStr_Format` (a `printf`-style formatter for `SChar`).

`SString_Literal` takes only a literal, `S("...")`, and reads its length from the literal's type.
A string you hold through a `const SChar*` is copied with `SString_FromCStr(arena, text)`;
passing one to `SString_Literal` doesn't compile.

`SStr_Format` and the `SChar` forms of `Log::Info`, `Log::Warn` and `Log::Error` check each
argument against its conversion. When one doesn't match, a debug build fails with the format and
the argument's place; a release build writes a marker in the text, such as
`<%s got a const char*>`, and goes on.

| Conversion | Takes |
|---|---|
| `%s` | a LoopUI string, `const SChar*` |
| `%hs` | a UTF-8 string, `const char*`: `argv`, a file, an HTTP body |
| `%d` `%u` `%x` | an `int`, `u32` or smaller |
| `%lld` `%llu` `%zu` | a 64-bit integer: `i64`, `u64`, `size_t` |
| `%f` `%g` | a `float` or `double` |

An `SString` doesn't compile as an argument: pass `SString_Cstr(s)`.

`wchar_t` is 16-bit on MSVC but 32-bit on clang/macOS, so `char16_t` keeps UTF-16 semantics
identical on every target. UTF-16 is deliberate rather than inherited: both text backends consume
UTF-16 code units (DirectWrite's `GetGlyphIndices`, Core Text's
`CTFontGetGlyphsForCharacters`), and the UI's caret, selection and emoji-cluster logic is indexed
in code units. Data at the edges — JSON, HTTP bodies, log files — is UTF-8, converted by `Text`.

## Memory

Application, frame, and UI payload allocations use `SArena`, a virtual-memory linear allocator.
UI-owned typed component payloads use aligned, type-sized slots in a dedicated arena. Pruned
or replaced slots are recycled by type; shutdown releases the arena. No `new`/`delete`.

| Arena | Lifetime | Holds |
|---|---|---|
| `PermanentArena` | App lifetime | Settings, fonts, persistent state, `SString` buffers |
| `FrameArena` | One frame | Temporary strings, per-frame UI data (auto-reset) |

Both are handed to `App::Initialize`; the frame arena is also reachable anywhere during `Build`
through `UI::GetArena()`.

An arena reserves address space up front and commits memory only as it is used: a page at a
time, at least doubling, up to 64 KB, then in 64 KB steps. A small arena costs a page or two, so
components can keep several without each paying for 64 KB.

An arena is used from one thread at a time: it takes no lock, and debug builds fail when two
threads meet in one. `SArena` is non-copyable, non-movable, and always allocated and passed by
pointer (`SArena*`).

| Call | Use it to |
|---|---|
| `SArena_Create({ .Name = "...", .Trim = ... })` | Make an arena, which is a pointer: its header leads its own reservation, 1 GB unless `.Reserve` says otherwise, and `SArena_Release` frees all of it. Reserving takes time with its size, about 5 µs a gigabyte on Windows, so reserve more only for an arena that can grow that far. The name appears in failures and leak reports. |
| `SArena_Push<T>(a, args...)`, `SArena_PushArray<T>(a, n)` | Allocate zero-backed, value-constructed memory in place (no stack temporary, runs default member initializers, checks `trivially_destructible`). A count that would overflow fails, naming the arena. `SArena_PushCopy<T>(a, src, n)` copies `n` trivially copyable items. |
| `SArena_PushArrayRaw<T>(a, n)`, `SArena_AllocRaw(a, bytes, align)` | Allocate uninitialized memory for immediately-overwritten buffers (poisoned with `0xCD` in Debug builds unless `SArenaFlag::NoPoison` is set). |
| `SArena_Mark`, `SArena_PopTo`, `SArenaScope` | Free everything allocated since a point. A scope pops on every way out. Debug builds fill what is freed. |
| `SArena_Scratch(outArena)` | Borrow one of the thread's two scratch arenas for a scope; it is never the arena you pass, which is where results go. |
| `SArena_Extend(a, block, old, new)` | Grow or shrink the most recent allocation in place. |
| `SArena_BeginWrite`, `SArena_EndWrite`, `SArena_IsWriting` | Write a stream of unknown length into the end of an arena, contiguously. |
| `SArena_Reset`, `SArena_Trim` | Empty an arena, keeping commit as its `.Trim` says (`Keep`, `Adaptive` or `Decommit`); give back commit above a size. |

Every arena is tracked until it is released: `SArena_Peak`, `SArena_LiveCount`, and
`SArena_ForEachLive` inspect live arenas, and releasing one twice fails in debug builds.

Objects that come and go one at a time take an `SPool` (`core/types/spool.h`) rather than an
arena each: `SPool_Create<T>("name")`, then `SPool_Alloc` (zeroed) and `SPool_Free`. Freed slots
are reused first, and a 64 KB slab that empties gives its pages back.

Generic interaction state lives on `UI::Element::State`. Component inputs, render inputs, and
retained animation state share the element's one typed `Data` payload. Application-specific
state belongs to the application, keyed by model identity rather than attached to a framework
component's payload.

> `loopui/loopui.h` contains no native OS headers. App code that needs a native API must include
> it explicitly.

## Naming

| Kind | Convention | Examples |
|---|---|---|
| Types | `S` prefix, no separator | `SChar`, `SString`, `SArray<T>`, `SArena`, `SLock` |
| Operations on a type | `SType_Verb` | `SStr_Length`, `SString_Make`, `SArray_Push`, `SArena_Push` |
| Standalone operations | `SVerb`, no separator | `SLockAcquire`, `SAtomicLoad`, `SCurrentThreadId` |
| Macros | `S_` prefix | `S_FAIL_IF`, `S_FAIL`, `S_FORCEINLINE`, `S_PLATFORM_WINDOWS` |
| Capability APIs | namespace, no prefix | `Text::Encoding`, `Input`, `UI::Input`, `Icons`, `Time`, `Log` |

The one deliberate exception is `S("...")`, the UTF-16 literal macro, which is the prefix itself.
CMake variables keep their own `LOOPUI_*` convention.

Stateful systems own their public functions and types through namespaces, and owned type names do
not repeat the owner: `Host::Config`, `Image::Handle`, `Json::Value`, `UI::Theme::Definition`,
`EventQueue::Queue`, `FileSystem::File`. Mutable subsystem state stays private behind focused
accessors. Stateless leaf components stay flat (`UI::Button`, `UI::Text`, `UI::Image`).
File-private symbols belong in anonymous namespaces; named `Internal` namespaces are reserved for
contracts shared across translation units.
