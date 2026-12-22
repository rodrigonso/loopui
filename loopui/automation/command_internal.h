#pragma once
#include "loopui/core/json.h"
#include "loopui/host/host_internal.h"
#include "loopui/platform/desktop/desktop.h"
#include "loopui/core/time.h"
#include "loopui/core/types/schar.h"
#include "loopui/platform/http/http.h"
#include "loopui/platform/input/input.h"

namespace Automation
{
    constexpr u32 DefaultFrameDeltaUs = 16667;
    constexpr u32 DefaultTimeoutMs = 5000;
    constexpr u32 MaxTimeoutMs = 300000;

    using ActionKind = Host::AutomationActionKind;
    enum class WindowAccess : u8 { Unsupported, Observe, Snapshot, Act };
    struct Command;
    using Handler = void(const Command&);

    namespace Handlers
    {
        Handler ResizeCommand;
        Handler QueryCommand;
        Handler ScreenshotCommand;
        Handler InkCommand;
        Handler ClickCommand;
        Handler HoverCommand;
        Handler DragCommand;
        Handler DropCommand;
        Handler TypeCommand;
        Handler KeyCommand;
        Handler ScrollCommand;
        Handler MagnifyCommand;
        Handler PointerCommand;
        Handler TouchCommand;
        Handler WaitCommand;
        Handler StepCommand;
        Handler AssertCommand;
        Handler PerfCommand;
        Handler PreferCommand;
        Handler DesktopCommand;
        Handler ClockCommand;
        Handler HttpCommand;
        Handler FilesCommand;
        void ReportSize();
        void ReportPreferences();
        void ReportClock();
    }

    enum class HttpAction : u8
    {
        Route,
        Fail,
        Hold,
        Release,
        Offline,
        Live,
        Requests,
    };

    // A system setting `prefer` changes in the running app, as a person would in the OS's settings.
    enum class Preference : u8
    {
        None,
        Theme,
        Scale,
        Motion,
    };

    struct PerfElementCounter
    {
        const SChar* Group;
        const SChar* Name;
    };
    constexpr PerfElementCounter PerfElementCounters[] = { { LOOPUI_S("elements"), LOOPUI_S("built") }, { LOOPUI_S("elements"), LOOPUI_S("created") },
        { LOOPUI_S("layout"), LOOPUI_S("computed") }, { LOOPUI_S("text"), LOOPUI_S("requests") }, { LOOPUI_S("text"), LOOPUI_S("shaped") } };
    constexpr u32 PerfElementCounterCount = LoopUI::ArrayCount(PerfElementCounters);
    u32 FindPerfElementCounter(const Json::Value& names);

    enum class PointerAction : u8
    {
        Move,
        Down,
        Up,
    };

    struct Predicate
    {
        Json::Value Property = {};
        const SChar* Operator = nullptr;
        Json::Value Value = {};
        const SChar* Text = nullptr;
        bool Missing = false;
    };

    struct Command
    {
        Handler* Run = nullptr;
        void (*Report)() = nullptr;
        WindowAccess Access = WindowAccess::Unsupported;
        ActionKind Kind = ActionKind::None;
        bool Wait = false;
        const SChar* ObserveId = nullptr;

        Json::Value Target = {};
        Predicate Condition = {};
        Json::Value Fields = {};
        u32 Depth = UINT32_MAX;
        bool OnlyDiagnostics = false;
        bool OnlyInteractive = false;

        const SChar* Text = nullptr;
        Input::Key Key = {};
        u16 Modifiers = 0;
        // key --action: press the chord the action is bound to here, plus Modifiers.
        const SChar* ActionId = nullptr;
        PointerAction Action = PointerAction::Move;
        Input::EventKind TouchKind = Input::EventKind::TouchDown;
        u32 TouchId = 1;
        Input::PointerButton Button = Input::PointerButton::Left;
        u32 Count = 1;
        Json::Value Destination = {};
        Point32 Offset = {};
        bool HasAimOffset = false;
        Point32 AimOffset = {};
        Point32 Point = {};
        bool HasPoint = false;
        Input::ScrollDelta Scroll = { .Unit = Input::ScrollUnit::Pixel };
        Input::MagnifyDelta Magnify = {};
        u32 Frames = 0;
        bool UserIdle = false;
        u32 DeltaUs = DefaultFrameDeltaUs;
        u32 TimeoutMs = 0; // 0 when not given.
        Size32 Size = {};
        const SChar* Out = nullptr;
        const SChar* Reference = nullptr;
        bool HasOrigin = false;
        Point32 Origin = {};
        u32 Tolerance = 0;
        bool Reset = false;
        u32 Top = 5;
        u32 By = 2;
        Automation::Preference Preference = Automation::Preference::None;
        bool Light = false;
        bool Reduced = false;
        f32 Scale = 1.0f;
        Desktop::Result DesktopAnswer = {};
        bool SetClock = false;
        Time::DateTime Clock = {};
        const SChar* Files = nullptr;
        const SChar* VirtualFiles = nullptr;
        const SChar* Url = nullptr;
        const SChar* PlainText = nullptr;
        const SChar* Html = nullptr;
        const SChar* ImagePath = nullptr;
        bool Hold = false;
        bool Leave = false;
        HttpAction Http = HttpAction::Requests;
        const SChar* Pattern = nullptr;
        bool HasMethod = false;
        Http::Method Method = Http::Method::Get;
        u32 Status = 200;
        const SChar* BodyPath = nullptr;
        const SChar* BodyJson = nullptr;
        Json::Value Headers = {};
        u32 Times = 0;
        u32 RequestId = 0;
        bool HasExpectedCount = false;
        u32 ExpectedCount = 0;
        bool PutFile = false;
        const SChar* Path = nullptr;
        const SChar* From = nullptr;
    };

    bool Parse(SArena* arena, const SChar* const* words, u32 count, Command* command, Json::Value* error);

    bool ParseInteger(const SChar* text, i64 low, i64 high, i64* result);
    bool ParseSize(const SChar* text, Size32* size);
    // A display scale from 1 to 4 with up to two decimals: 1, 1.25, 1.5, 2.
    bool ParseScale(const SChar* text, f32* scale);
    // light or dark.
    bool ParseTheme(const SChar* text, bool* light);
    // A local date and time from 1970 to 9999: 2026-01-15T09:30, with :SS optional, or a date alone for midnight.
    bool ParseClock(const SChar* text, Time::DateTime* time);
    constexpr const SChar* c_scaleMessage = LOOPUI_S("--scale takes a display scale from 1 to 4, such as 1.5 for 150%.");
    constexpr const SChar* c_themeMessage = LOOPUI_S("--theme takes light or dark.");
    constexpr const SChar* c_clockMessage = LOOPUI_S("--clock takes a local date and time, such as 2026-01-15T09:30 or 2026-01-15.");

    bool TakesValue(const SChar* option);
    bool TakesPath(const SChar* option);
    const SChar* ResolvePaths(SArena* arena, const SChar* option, const SChar* value,
        bool (*resolve)(const SChar* path, SChar* absolute, u32 capacity, void* user), void* user);

    struct OptionInfo
    {
        const SChar* Name;
        bool TakesValue;
    };
    struct LaunchOptions
    {
        enum Field : u32 { Size, Scale, Theme, Clock, ReducedMotion, Pace, Count };
        static constexpr OptionInfo Fields[Count] = {
            { LOOPUI_S("--size"), true }, { LOOPUI_S("--scale"), true }, { LOOPUI_S("--theme"), true },
            { LOOPUI_S("--clock"), true }, { LOOPUI_S("--reduced-motion"), false }, { LOOPUI_S("--time"), true },
        };
        bool Offline = false;
        bool Preflight = false;

        const SChar* Parse(const SChar* const* values);
        const Host::OffscreenDesc& Settings() const { return Resolved; }
        const SChar* Argument(u32 field) const { return Arguments[field]; }
        bool Stepped() const; // Time stands still between commands.
        void Inherit(const LaunchOptions& other);
        bool operator==(const LaunchOptions& other) const;

    private:
        Host::OffscreenDesc Resolved = {};
        // Preserve omitted options and the original spelling for session storage and argv.
        const SChar* Arguments[Count] = {};
    };

    struct ArgumentSlots
    {
        const SChar** Values = nullptr;
        const SChar** Positionals = nullptr;
        u32 Capacity = 0;
        u32 PositionalCount = 0;
        const SChar* Problem = nullptr;
        const SChar* Option = nullptr;
    };
    bool ReadArguments(const SChar* const* words, u32 count, const OptionInfo* options, u32 optionCount, u64 allowed,
        u32 minPositionals, u32 maxPositionals, ArgumentSlots* slots);

    bool Split(SArena* arena, const SChar* line, u32 length, const SChar*** words, u32* count);
}
