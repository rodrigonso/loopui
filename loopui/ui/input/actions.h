#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"
#include "loopui/platform/input/input.h"

struct SArena;

namespace UI::Input
{
    struct ActionHandle
    {
        u32 Value = 0;

        constexpr bool IsValid() const { return Value != 0; }
        constexpr explicit operator bool() const { return IsValid(); }
        constexpr bool operator==(const ActionHandle& other) const { return Value == other.Value; }
        constexpr bool operator!=(const ActionHandle& other) const { return Value != other.Value; }
    };

    enum class ActionScope : u8
    {
        ActiveElement,
        NavRoot,
        Global,
    };

    enum class Semantic : u8
    {
        None,
        Navigate,
        Edit,
        Accept,
        Cancel
    };

    enum class KeyboardCapture : u8
    {
        None = 0,
        FocusNav = 1 << 0,
        Cancel = 1 << 1,
        Activate = 1 << 2,
        All = FocusNav | Cancel | Activate,
    };

    constexpr KeyboardCapture operator|(KeyboardCapture a, KeyboardCapture b) { return (KeyboardCapture)((u8)a | (u8)b); }

    constexpr KeyboardCapture operator&(KeyboardCapture a, KeyboardCapture b) { return (KeyboardCapture)((u8)a & (u8)b); }

    constexpr bool HasKeyboardCapture(KeyboardCapture mask, KeyboardCapture bit) { return (mask & bit) != KeyboardCapture::None; }

    enum class KeyboardReservation : u8
    {
        None,
        FocusNav,
        Cancel,
        Activate,
        Always,
    };

    enum class Unit : u8
    {
        Char,
        Word,
        Line,
        Page,
        Document
    };

    enum class EditOp : u8
    {
        None,
        Delete,
        Copy,
        Cut,
        Paste,
        SelectAll,
        Undo,
        Redo
    };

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

    struct Binding
    {
        ::Input::KeyChord Chord = {};
        u16 OptionalModifiers = 0;
        u16 ForbiddenModifiers = 0;
    };

    enum class RepeatPolicy : u8
    {
        InitialPressOnly,
        AllowRepeat,
    };

    struct BindingView
    {
        const Binding* Items = nullptr;
        u32 Count = 0;

        constexpr BindingView() = default;
        constexpr BindingView(const Binding* items, u32 count) : Items(items), Count(count) {}

        template <u32 N> constexpr BindingView(const Binding (&arr)[N]) : Items(arr), Count(N) {}
    };

    struct ChordView
    {
        const ::Input::KeyChord* Items = nullptr;
        u32 Count = 0;

        constexpr ChordView() = default;
        constexpr ChordView(const ::Input::KeyChord* items, u32 count) : Items(items), Count(count) {}

        template <u32 N> constexpr ChordView(const ::Input::KeyChord (&arr)[N]) : Items(arr), Count(N) {}
    };

    struct ActionOptions
    {
        const SChar* _Label = nullptr;
        const SChar* _Description = nullptr;
        Binding _InlineDefault = {};
        const Binding* _DefaultItems = nullptr;
        u32 _DefaultCount = 0;
        ActionScope _Scope = ActionScope::Global;
        ActionSemantics _Semantics = {};
        KeyboardReservation _Reservation = KeyboardReservation::Always;
        bool _HasInlineDefault = false;
        bool _HasReservation = false;
        bool _AllowRepeat = false;
        bool _Locked = false;
        bool _PlatformDefaults = false;

        ActionOptions& Label(const SChar* label)
        {
            _Label = label;
            return *this;
        }
        ActionOptions& Description(const SChar* desc)
        {
            _Description = desc;
            return *this;
        }

        ActionOptions& Default(Binding binding)
        {
            _InlineDefault = binding;
            _HasInlineDefault = true;
            _DefaultItems = nullptr;
            _DefaultCount = 0;
            return *this;
        }

        ActionOptions& Default(::Input::KeyChord chord) { return Default(Binding{ chord }); }

        ActionOptions& Defaults(BindingView view)
        {
            _DefaultItems = view.Items;
            _DefaultCount = view.Count;
            _HasInlineDefault = false;
            return *this;
        }

        template <u32 N> ActionOptions& Defaults(const Binding (&arr)[N])
        {
            _DefaultItems = arr;
            _DefaultCount = N;
            _HasInlineDefault = false;
            return *this;
        }

        ActionOptions& PlatformDefaults(bool platform = true)
        {
            _PlatformDefaults = platform;
            return *this;
        }

        ActionOptions& Scope(ActionScope scope)
        {
            _Scope = scope;
            return *this;
        }
        ActionOptions& Semantics(ActionSemantics s)
        {
            _Semantics = s;
            return *this;
        }

        ActionOptions& Reservation(KeyboardReservation reservation)
        {
            _Reservation = reservation;
            _HasReservation = true;
            return *this;
        }

        ActionOptions& Locked(bool locked = true)
        {
            _Locked = locked;
            return *this;
        }

        ActionOptions& AllowRepeat(bool allow = true)
        {
            _AllowRepeat = allow;
            return *this;
        }
    };

    ActionHandle RegisterAction(const SChar* id, const ActionOptions& options);

    struct UseOptions
    {
        bool _Enabled = true;

        UseOptions& Enabled(bool enabled = true)
        {
            _Enabled = enabled;
            return *this;
        }
    };

    bool Use(ActionHandle handle, const UseOptions& options = {});

    struct BindingConflict
    {
        ActionHandle ExistingHandle = {};
        const SChar* ExistingActionId = nullptr;
        ::Input::KeyChord Chord = {};
    };

    enum class BindingChangeStatus : u8
    {
        Applied,
        UnknownAction,
        InvalidBinding,
        DuplicateBinding,
        Conflict,
        Locked,
    };

    struct BindingChangeResult
    {
        BindingChangeStatus Status = BindingChangeStatus::InvalidBinding;
        BindingConflict Conflict = {};

        bool Applied() const { return Status == BindingChangeStatus::Applied; }
    };

    BindingChangeResult SetBindings(ActionHandle handle, ChordView bindings);

    template <u32 N> BindingChangeResult SetBindings(ActionHandle handle, const ::Input::KeyChord (&arr)[N])
    {
        return SetBindings(handle, ChordView(arr));
    }

    BindingChangeResult SetBinding(ActionHandle handle, ::Input::KeyChord chord);
    BindingChangeResult ClearBindings(ActionHandle handle);
    BindingChangeResult ResetBindings(ActionHandle handle);
    void ResetAllBindings();

    BindingView GetBindings(ActionHandle handle);
    BindingView GetDefaultBindings(ActionHandle handle);
    const SChar* GetBindingLabel(SArena* arena, ActionHandle handle, u32 bindingIndex = 0);

    struct ActionInfo
    {
        ActionHandle Handle = {};
        const SChar* Id = nullptr;
        const SChar* Label = nullptr;
        const SChar* Description = nullptr;
        BindingView DefaultBindings = {};
        BindingView Bindings = {};
        ActionScope Scope = ActionScope::Global;
        ActionSemantics Semantics = {};
        RepeatPolicy Repeat = RepeatPolicy::InitialPressOnly;
        bool Locked = false;
        bool Active = false;
        bool Enabled = false;
    };

    u32 GetActions(SArena* arena, ActionInfo** outActions);

    ActionSemantics GetSemantics(ActionHandle handle);
    ActionScope GetScope(ActionHandle handle);

    enum class CaptureState : u8
    {
        Idle,
        Waiting,
        Applied,
        Cancelled,
        Rejected,
    };

    struct CaptureResult
    {
        CaptureState State = CaptureState::Idle;
        ActionHandle Handle = {};
        const SChar* ActionId = nullptr;
        ::Input::KeyChord Chord = {};
        BindingChangeResult Change = {};
    };

    struct CaptureOptions
    {
        static constexpr u32 AllBindings = 0xffffffffu;
        u32 _Slot = AllBindings;

        // The captured chord replaces the action's binding at this index, or is added when the index
        // is the action's binding count. Without a slot it replaces all of them.
        CaptureOptions& Slot(u32 index)
        {
            _Slot = index;
            return *this;
        }
    };

    bool BeginCapture(ActionHandle handle, const CaptureOptions& options = {});
    void CancelCapture();
    CaptureResult GetCaptureResult();
}
