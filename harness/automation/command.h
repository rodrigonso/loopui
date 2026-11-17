#pragma once
#include "loopui/core/json.h"
#include "loopui/core/types/schar.h"
#include "loopui/platform/input/input.h"

// The language of automation commands: the words of a script line, such as
// { "click", "save", "--wait" }, parsed and checked into a Command an engine can run. It needs no
// app, so the loopui CLI checks commands with it before sending them.
namespace Harness::Automation
{
    // A frame at 60 Hz: what wait --frames, and every frame an action steps, advance the clock by.
    constexpr u32 DefaultFrameDeltaUs = 16667;

    enum class Verb : u8
    {
        Resize,
        Query,
        Screenshot,
        Ink,
        Click,
        Hover,
        Drag,
        Type,
        Key,
        Scroll,
        Pointer,
        Wait,
        Assert,
        Perf,
    };

    // The work perf counts for each element as well as in all, by the group and name its report gives
    // it, as in elements.built.
    struct PerfElementCounter
    {
        const SChar* Group;
        const SChar* Name;
    };
    constexpr PerfElementCounter PerfElementCounters[] = { { S("elements"), S("built") }, { S("elements"), S("created") },
        { S("layout"), S("computed") }, { S("text"), S("requests") }, { S("text"), S("shaped") } };
    constexpr u32 PerfElementCounterCount = sizeof(PerfElementCounters) / sizeof(PerfElementCounters[0]);
    // The index in PerfElementCounters of the one a path of names, such as ["layout", "computed"],
    // names; PerfElementCounterCount for none.
    u32 FindPerfElementCounter(const Json::Value& names);

    enum class PointerAction : u8
    {
        Move,
        Down,
        Up,
    };

    // A parsed command. Strings point into the words it was parsed from or the arena it was parsed
    // with. A field holds its default when the command does not take it or was not given it.
    struct Command
    {
        Automation::Verb Verb = Automation::Verb::Query;
        // --frame N: fail with stale_frame once the UI has moved past frame N.
        bool HasFrame = false;
        u32 Frame = 0;
        // --wait: let the app settle afterwards.
        bool Wait = false;

        // An element id, or {id, type, name, elementId} or {path}; null when no target was given.
        Json::Value Target = {};
        // For wait and assert with a target: {target, exists}, or {target, property, operator, value,
        // text}, where value is the operand parsed as JSON when it parses and text is it as given. For a
        // perf assertion: {target, property, operator, value, text}, where property names a counter.
        Json::Value Condition = {};
        // query --fields: paths of names, starting with id and elementId; null for every field.
        Json::Value Fields = {};
        // query --depth: levels below the root, or below each element the target matches.
        u32 Depth = UINT32_MAX;

        // type.
        const SChar* Text = nullptr;
        // key, and the modifiers held for pointer, click and drag.
        Input::Key Key = {};
        u16 Modifiers = 0;
        // pointer, and click's --button.
        PointerAction Action = PointerAction::Move;
        Input::PointerButton Button = Input::PointerButton::Left;
        // click --count: 2 for a double-click, 3 for a triple-click.
        u32 Count = 1;
        // drag --to: the id of the element to drop on, null with --by.
        Json::Value Destination = {};
        // drag --by: how far to drag, in logical pixels.
        Point32 Offset = {};
        // click, hover and drag --offset: where in the target's hit area to aim, from its top-left;
        // its centre without one.
        bool HasAimOffset = false;
        Point32 AimOffset = {};
        // pointer, and ink --at, in logical pixels.
        Point32 Point = {};
        bool HasPoint = false;
        // scroll, in pixels.
        f32 ScrollX = 0;
        f32 ScrollY = 0;
        // wait --frames: step exactly this many frames; 0 to wait for a condition instead.
        u32 Frames = 0;
        u32 DeltaUs = DefaultFrameDeltaUs;
        // wait for a condition.
        u32 MaxFrames = 600;
        u32 TimeoutMs = 5000;
        // resize, in logical pixels.
        Size32 Size = {};
        // screenshot: where the image goes, or the image of differences with --reference; null for
        // the engine's image directory.
        const SChar* Out = nullptr;
        // screenshot --reference: compare with this image instead of saving one.
        const SChar* Reference = nullptr;
        bool HasOrigin = false;
        Point32 Origin = {};
        // ink and screenshot --reference.
        u32 Tolerance = 0;
        // perf --reset: zero the counters instead of reporting them.
        bool Reset = false;
        // perf --top: how many of the busiest elements a report lists.
        u32 Top = 5;
        // perf --by: the index in PerfElementCounters the busiest elements are ranked by.
        u32 By = 2;
    };

    // Parses words, the first of them the command's name. On failure error is
    // { "code": "invalid_arguments", "message": "...", ... }.
    bool Parse(SArena* arena, const SChar* const* words, u32 count, Command* command, Json::Value* error);

    // A decimal integer within [low, high].
    bool ParseInteger(const SChar* text, i64 low, i64 high, i64* result);
    // WIDTHxHEIGHT, such as 1024x768, each from 1 to 16384.
    bool ParseSize(const SChar* text, Size32* size);

    // Whether a name is a command's.
    bool IsCommand(const SChar* name);
    // Whether an option of any command takes a value, as --out does.
    bool TakesValue(const SChar* option);
    // Whether an error means the command could not be carried out at all, rather than that it ran
    // and failed: arguments that make no sense, or an app that has closed.
    bool IsFatal(const SChar* code);

    // An option, such as --wait or --out PATH, and whether a value follows it.
    struct OptionInfo
    {
        const SChar* Name;
        bool TakesValue;
    };
    // Where ReadArguments puts a command's words.
    struct ArgumentSlots
    {
        // The value of each option given, at its index in the options; "" for one that takes no value.
        const SChar** Values = nullptr;
        // The other words, and every word after --, in order: up to Capacity of them.
        const SChar** Positionals = nullptr;
        u32 Capacity = 0;
        u32 PositionalCount = 0;
        // Why the words could not be read, and the option that is about, if any.
        const SChar* Problem = nullptr;
        const SChar* Option = nullptr;
    };
    // Reads the words that follow a command's name, the same way for every loopui command. allowed
    // has a bit for each option, by its index, that the command takes.
    bool ReadArguments(const SChar* const* words, u32 count, const OptionInfo* options, u32 optionCount, u32 allowed,
        u32 minPositionals, u32 maxPositionals, ArgumentSlots* slots);

    // Splits a script line into words. Whitespace separates words; "..." quotes with the escapes
    // \" \\ \n and \t, and '...' quotes literally. False when a quote is not closed.
    bool Split(SArena* arena, const SChar* line, u32 length, const SChar*** words, u32* count);
}
