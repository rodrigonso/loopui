#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"
#include "loopui/platform/windowing/windowing.h"

struct SArena;

namespace UI
{
    namespace FrameReason
    {
        enum : u32
        {
            Input = 1 << 0,
            Animation = 1 << 1,
            Layout = 1 << 2,
            Window = 1 << 3,
        };
    }

    struct Environment
    {
        Size32 Viewport = {};
        f32 Scale = 1.0f;
        Windowing::AppBarMetrics AppBar = {};
        u32 DoubleClickTimeMs = 500;
        bool SystemDark = true;
        bool ReducedMotion = false;
        bool Maximized = false;
        // The harness drives the app, offscreen: leave the desktop alone (don't open links, read the
        // system clipboard or register hotkeys).
        bool Automated = false;
    };

    enum class WindowCommand : u8
    {
        Minimize,
        ToggleMaximize,
        Close,
    };

    enum class ComponentSize : u8
    {
        Small = 0,
        Medium,
        Large,
        Count
    };

    void RequestNextFrame(u32 reason);
    void RequestFrameAfter(u64 delayUs);
    u64 GetFrameTimeUs();
    f32 GetFrameDeltaMs();
    const Environment& GetEnvironment();
    inline bool IsAutomated() { return GetEnvironment().Automated; }
    void RequestWindowCommand(WindowCommand command);

    namespace Clipboard
    {
        bool SetText(const SChar* text, u32 length);
        SChar* GetText(SArena* arena, u32* outLength);
    }

    namespace Input
    {
        struct ActionHandle
        {
            u32 Value = 0;

            constexpr bool IsValid() const { return Value != 0; }
            constexpr explicit operator bool() const { return IsValid(); }
            constexpr bool operator==(const ActionHandle& other) const { return Value == other.Value; }
            constexpr bool operator!=(const ActionHandle& other) const { return Value != other.Value; }
        };

        enum class ActionScope : u8 { ActiveElement, NavRoot, Global };
        enum class Semantic : u8 { None, Navigate, Edit, Accept, Cancel };
        enum class Unit : u8 { Char, Word, Line, Page, Document };
        enum class EditOp : u8 { None, Delete, Copy, Cut, Paste, SelectAll, Undo, Redo };

        struct ActionSemantics
        {
            Semantic Kind = Semantic::None;
            EditOp Op = EditOp::None;
            Unit DeltaUnit = Unit::Char;
            i8 DeltaX = 0;
            i8 DeltaY = 0;
        };

        struct NavigateInfo
        {
            bool Valid = false;
            Unit DeltaUnit = Unit::Char;
            i8 DeltaX = 0;
            i8 DeltaY = 0;
            bool KeepMark = false;
        };

        struct EditInfo
        {
            bool Valid = false;
            EditOp Op = EditOp::None;
            Unit DeltaUnit = Unit::Char;
            i8 DeltaX = 0;
        };
    }

    namespace Internal
    {
        struct HostCallbacks
        {
            void* User = nullptr;
            void (*RequestNextFrame)(void* user, u32 reason) = nullptr;
            void (*RequestFrameAfter)(void* user, u64 delayUs) = nullptr;
            void (*RequestWindowCommand)(void* user, WindowCommand command) = nullptr;
            bool (*SetClipboardText)(void* user, const SChar* text, u32 length) = nullptr;
            SChar* (*GetClipboardText)(void* user, SArena* arena, u32* outLength) = nullptr;
            void (*SaveSettings)(void* user) = nullptr;
            void (*RequestSaveSettings)(void* user) = nullptr;
        };

        struct FrameState;
        FrameState* CreateFrameState(SArena* permanentArena, const Environment& initialEnv, const HostCallbacks& host);
        void BindFrameState(FrameState* state);
        void SetFrameState(const Environment& env, u64 frameTimeUs, f32 frameDeltaMs);
        void SetMotionReduced(bool reduced);
        bool IsMotionReduced();
        void SaveSettings();
        void RequestSaveSettings();
    }
}
