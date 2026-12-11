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
    static_assert(sizeof(ActionHandle) == 4);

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

    struct Binding
    {
        ::Input::KeyChord Chord = {};
        u16 OptionalModifiers = 0;
        u16 ForbiddenModifiers = 0;

        constexpr bool operator==(const Binding&) const = default;
    };

    template <typename T> struct SpanView
    {
        const T* Items = nullptr;
        u32 Count = 0;

        constexpr SpanView() = default;
        constexpr SpanView(const T* items, u32 count) : Items(items), Count(count) {}
        template <u32 N> constexpr SpanView(const T (&arr)[N]) : Items(arr), Count(N) {}
    };

    using BindingView = SpanView<Binding>;
    using ChordView = SpanView<::Input::KeyChord>;

    struct ActionOptions
    {
        const SChar* _Label = nullptr;
        const SChar* _Description = nullptr;
        Binding _InlineDefault = {};
        const Binding* _DefaultItems = nullptr;
        u32 _DefaultCount = 0;
        ActionScope _Scope = ActionScope::Global;
        ActionSemantics _Semantics = {};
        bool _HasInlineDefault = false;
        bool _AllowRepeat = false;
        bool _Locked = false;

        ActionOptions& Label(const SChar* v) { _Label = v; return *this; }
        ActionOptions& Description(const SChar* v) { _Description = v; return *this; }
        ActionOptions& Default(Binding b) { _InlineDefault = b; _HasInlineDefault = true; _DefaultItems = nullptr; _DefaultCount = 0; return *this; }
        ActionOptions& Default(::Input::KeyChord c) { return Default(Binding{ c }); }
        ActionOptions& Defaults(BindingView v) { _DefaultItems = v.Items; _DefaultCount = v.Count; _HasInlineDefault = false; return *this; }
        template <u32 N> ActionOptions& Defaults(const Binding (&arr)[N]) { return Defaults(BindingView(arr)); }
        ActionOptions& Scope(ActionScope s) { _Scope = s; return *this; }
        ActionOptions& Semantics(ActionSemantics s) { _Semantics = s; return *this; }
        ActionOptions& Locked(bool v = true) { _Locked = v; return *this; }
        ActionOptions& AllowRepeat(bool v = true) { _AllowRepeat = v; return *this; }
    };

    ActionHandle RegisterAction(const SChar* id, const ActionOptions& options);
    void ClearDefaultBindings(ActionHandle handle);
    void ClearDefaultBindings(SpanView<ActionHandle> handles);
    template <u32 N> void ClearDefaultBindings(const ActionHandle (&arr)[N]) { ClearDefaultBindings(SpanView<ActionHandle>(arr)); }
    bool Use(ActionHandle handle, bool enabled = true);

    struct BindingConflict
    {
        ActionHandle ExistingHandle = {};
        const SChar* ExistingActionId = nullptr;
        ::Input::KeyChord Chord = {};
    };

    enum class BindingChangeStatus : u8 { Applied, UnknownAction, InvalidBinding, DuplicateBinding, Conflict, Locked };

    struct BindingChangeResult
    {
        BindingChangeStatus Status = BindingChangeStatus::InvalidBinding;
        BindingConflict Conflict = {};
        bool Applied() const { return Status == BindingChangeStatus::Applied; }
    };

    BindingChangeResult SetBindings(ActionHandle handle, ChordView bindings);
    template <u32 N> BindingChangeResult SetBindings(ActionHandle handle, const ::Input::KeyChord (&arr)[N]) { return SetBindings(handle, ChordView(arr)); }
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
        bool AllowRepeat = false;
        bool Locked = false;
        bool Active = false;
        bool Enabled = false;
    };

    u32 GetActions(SArena* arena, ActionInfo** outActions);
    ActionSemantics GetSemantics(ActionHandle handle);
    ActionScope GetScope(ActionHandle handle);

    enum class CaptureState : u8 { Idle, Waiting, Applied, Cancelled, Rejected };

    struct CaptureResult
    {
        CaptureState State = CaptureState::Idle;
        ActionHandle Handle = {};
        const SChar* ActionId = nullptr;
        ::Input::KeyChord Chord = {};
        BindingChangeResult Change = {};
    };

    inline constexpr u32 CaptureAllSlots = 0xffffffffu;
    bool BeginCapture(ActionHandle handle, u32 slot = CaptureAllSlots);
    void CancelCapture();
    CaptureResult GetCaptureResult();

    namespace Builtins
    {
        inline constexpr ActionHandle MoveCharacterPrevious   = { 1 };
        inline constexpr ActionHandle MoveCharacterNext       = { 2 };
        inline constexpr ActionHandle MoveUp                  = { 3 };
        inline constexpr ActionHandle MoveDown                = { 4 };
        inline constexpr ActionHandle MovePageUp              = { 5 };
        inline constexpr ActionHandle MovePageDown            = { 6 };
        inline constexpr ActionHandle MoveWordPrevious        = { 7 };
        inline constexpr ActionHandle MoveWordNext            = { 8 };
        inline constexpr ActionHandle MoveLineStart           = { 9 };
        inline constexpr ActionHandle MoveLineEnd             = { 10 };
        inline constexpr ActionHandle MoveDocumentStart       = { 11 };
        inline constexpr ActionHandle MoveDocumentEnd         = { 12 };
        inline constexpr ActionHandle DeleteCharacterPrevious = { 13 };
        inline constexpr ActionHandle DeleteCharacterNext     = { 14 };
        inline constexpr ActionHandle DeleteWordPrevious      = { 15 };
        inline constexpr ActionHandle DeleteWordNext          = { 16 };
        inline constexpr ActionHandle Copy                    = { 17 };
        inline constexpr ActionHandle Cut                     = { 18 };
        inline constexpr ActionHandle Paste                   = { 19 };
        inline constexpr ActionHandle SelectAll               = { 20 };
        inline constexpr ActionHandle Undo                    = { 21 };
        inline constexpr ActionHandle Redo                    = { 22 };
        inline constexpr ActionHandle Accept                  = { 23 };
        inline constexpr ActionHandle Cancel                  = { 24 };
        inline constexpr ActionHandle FocusNext               = { 25 };
        inline constexpr ActionHandle FocusPrevious           = { 26 };
        inline constexpr ActionHandle Activate                = { 27 };
        inline constexpr ActionHandle ReleaseKeyboardCapture  = { 28 };
        inline constexpr ActionHandle ReorderPrevious         = { 29 };
        inline constexpr ActionHandle ReorderNext             = { 30 };
        inline constexpr ActionHandle FocusMenuBar            = { 31 };
        inline constexpr ActionHandle NewTab                  = { 32 };
        inline constexpr ActionHandle CloseTab                = { 33 };
        inline constexpr ActionHandle NextTab                 = { 34 };
        inline constexpr ActionHandle PreviousTab             = { 35 };
        inline constexpr u32 SelectTabCount = 9;
        inline constexpr ActionHandle SelectTab[SelectTabCount] = {
            { 36 }, { 37 }, { 38 }, { 39 }, { 40 }, { 41 }, { 42 }, { 43 }, { 44 },
        };
        inline constexpr u32 TabActionCount = 13;
        inline constexpr ActionHandle TabActions[TabActionCount] = {
            NewTab, CloseTab, NextTab, PreviousTab,
            SelectTab[0], SelectTab[1], SelectTab[2], SelectTab[3], SelectTab[4],
            SelectTab[5], SelectTab[6], SelectTab[7], SelectTab[8],
        };
    }
}
