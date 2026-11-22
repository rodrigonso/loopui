#include "loopui/pch.h"
#include "loopui/ui/components/flyouts/menu_bar.h"
#include "loopui/ui/components/button.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/container.h"
#include "loopui/ui/input/builtin_actions.h"
#include "loopui/runtime/runtime.h"

namespace UI::MenuBar
{
    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 2);
        Json::ObjectSet(arena, &value, S("count"), Json::MakeNumber(data.Count));
        Json::ObjectSet(arena, &value, S("openIndex"), Json::MakeNumber(data.OpenIndex));
        return value;
    }

    struct Entry
    {
        u64 Key = 0;
        DropdownMenu::State* Menu = nullptr;
        ElementID TriggerID = {};
        u32 BuiltFrame = 0;
        i32 FrameIndex = -1;
        Entry* Next = nullptr;
        Entry* FrameNext = nullptr;
    };

    struct State
    {
        SArena* Arena = nullptr;
        Entry* First = nullptr;
        KeyboardFocusInfo ReturnFocus = {};
        ElementID FirstTriggerID = {};
        Point32 LastMouse = {};
        u8 AltArmed : 1 = false;
        u8 HadFocus : 1 = false;

        Entry* _FrameFirst = nullptr;
        Entry* _FrameLast = nullptr;
        Entry* _FrameCurrent = nullptr;
        Entry* _FrameOpenAtStart = nullptr;
        i32 _FrameCount = 0;
        i32 _FrameNavigateFrom = -1;
        i8 _FrameNavigateDir = 0;
        u8 _FrameMouseMoved : 1 = false;
    };

    namespace
    {
        Entry* OpenEntry(const State* state)
        {
            for (Entry* entry = state->First; entry; entry = entry->Next)
            {
                if (DropdownMenu::IsOpen(entry->Menu)) return entry;
            }
            return nullptr;
        }

        bool OwnsFocus(const State* state)
        {
            const KeyboardFocusInfo focus = GetKeyboardFocus();
            if (focus.State == KeyboardFocusState::None) return false;
            for (const Entry* entry = state->First; entry; entry = entry->Next)
            {
                if (entry->TriggerID == focus.TargetID) return true;
            }
            return false;
        }

        bool PointerOver(const Element* element)
        {
            if (!element) return false;
            const Point32 point = GetMousePositionInScrollSpace(element);
            const Rect32& rect = element->Geometry.BorderRect;
            return point.X >= rect.Left && point.X < rect.Right && point.Y >= rect.Top && point.Y < rect.Bottom;
        }

        void RestoreFocus(State* state)
        {
            const KeyboardFocusInfo previous = state->ReturnFocus;
            state->ReturnFocus = {};
            if (previous.State != KeyboardFocusState::None && GetElement(previous.TargetID)) SetKeyboardFocus(previous.TargetID, previous.State);
            else if (Element* focused = GetElement(GetKeyboardFocus().TargetID)) SetKeyboardFocus(focused->ID, KeyboardFocusState::None);
        }

        void ToggleBarFocus(State* state)
        {
            if (Entry* open = OpenEntry(state))
            {
                DropdownMenu::Close(open->Menu);
                SetKeyboardFocus(open->TriggerID, KeyboardFocusState::Hot);
                return;
            }
            if (OwnsFocus(state))
            {
                RestoreFocus(state);
                return;
            }
            if (!state->FirstTriggerID.IsValid()) return;
            state->ReturnFocus = GetKeyboardFocus();
            SetKeyboardFocus(state->FirstTriggerID, KeyboardFocusState::Hot);
        }

        bool TakeAltTap(State* state)
        {
            if (!S_PLATFORM_WINDOWS) return false;
            bool tapped = false;
            for (Event* evt = nullptr; NextEvent(&evt);)
            {
                if (evt->Kind == EventKind::InputReset || evt->Kind == EventKind::PointerDown)
                {
                    state->AltArmed = false;
                    continue;
                }
                if (evt->Kind != EventKind::Key) continue;
                const ::Input::KeyCode code = evt->Key.AsKeyCode();
                const bool alt = code == ::Input::KeyCode::AltLeft || code == ::Input::KeyCode::AltRight;
                if (evt->KeyPhase == ::Input::KeyPhase::Press) state->AltArmed = alt && (evt->Modifiers & ~::Input::Modifier::Alt) == 0;
                else if (evt->KeyPhase == ::Input::KeyPhase::Release && alt && state->AltArmed)
                {
                    state->AltArmed = false;
                    tapped = true;
                }
            }
            return tapped;
        }

        Entry* Resolve(State* state, const SChar* id)
        {
            const u64 key = Hash64Chars(id, SStr_Length(id));
            const u32 frame = GetCurrentFrame();
            Entry* spare = nullptr;
            for (Entry* entry = state->First; entry; entry = entry->Next)
            {
                if (entry->Key == key) return entry;
                if (!spare && entry->BuiltFrame + 1 < frame && !DropdownMenu::IsOpen(entry->Menu)) spare = entry;
            }
            Entry* entry = spare;
            if (!entry)
            {
                entry = SArena_PushAndZeroStruct(state->Arena, Entry);
                *entry = {};
                entry->Menu = DropdownMenu::MakeState(state->Arena);
                entry->Next = state->First;
                state->First = entry;
            }
            entry->Key = key;
            return entry;
        }

        const SChar* MenuID(const SChar* id)
        {
            static constexpr SChar c_suffix[] = S("_menu");
            const u32 length = SStr_Length(id);
            SChar* out = (SChar*)SArena_Alloc(GetArena(), sizeof(SChar) * length + sizeof(c_suffix), alignof(SChar));
            memcpy(out, id, sizeof(SChar) * length);
            memcpy(out + length, c_suffix, sizeof(c_suffix));
            return out;
        }

        void OpenFrom(State* state, Entry* entry, Entry* from)
        {
            if (from && from != entry) DropdownMenu::Close(from->Menu);
            DropdownMenu::Open(entry->Menu);
            Runtime::RequestNextFrame(Runtime::FrameReason::Input);
        }
    }

    State* MakeState(SArena* arena)
    {
        State* state = SArena_PushAndZeroStruct(arena, State);
        *state = {};
        state->Arena = arena;
        return state;
    }

    void ReleaseState(State* state)
    {
        if (!state) return;
        for (Entry* entry = state->First; entry; entry = entry->Next) DropdownMenu::ReleaseState(entry->Menu);
    }

    bool IsOpen(const State* state) { return state && OpenEntry(state) != nullptr; }

    void Close(State* state)
    {
        if (Entry* open = state ? OpenEntry(state) : nullptr) DropdownMenu::Close(open->Menu);
    }

    Element& BeginBuild(const SChar* id, State* state, const Options& options)
    {
        S_FAIL_IF(id == nullptr || state == nullptr);

        state->_FrameFirst = state->_FrameLast = state->_FrameCurrent = nullptr;
        state->_FrameCount = 0;
        state->_FrameNavigateFrom = -1;
        state->_FrameNavigateDir = 0;
        state->_FrameOpenAtStart = OpenEntry(state);

        const Point32 mouse = GetMousePosition();
        state->_FrameMouseMoved = mouse.X != state->LastMouse.X || mouse.Y != state->LastMouse.Y;
        state->LastMouse = mouse;

        const bool focusLost = state->HadFocus && !state->_FrameOpenAtStart && GetKeyboardFocus().State == KeyboardFocusState::None;
        if (focusLost && state->ReturnFocus.State != KeyboardFocusState::None) RestoreFocus(state);

        const bool altTap = TakeAltTap(state);
        if (Input::Use(Input::Builtins::Get().FocusMenuBar) || altTap) ToggleBarFocus(state);

        ElementOptions defaults = ElementOptions{}.Width(SizeFill()).Height(SizeFit()).Row().AlignItems(AlignItems::Center).Gap(Sp(Theme::Spacing::XXS));
        ElementOptions bar = MergeElementOptions(options, defaults);
        bar.Behavior.KeyboardNavRootX = true;
        bar.Behavior.KeyboardNavRootTransparent = true;
        return BeginContainer<Result>(id, bar);
    }

    DropdownMenu::State* BeginMenu(const SChar* id, State* state, SString label, const DropdownMenu::Options& options)
    {
        S_FAIL_IF(id == nullptr);
        S_FAIL_IF(state->_FrameCurrent != nullptr, S("MenuBar::BeginMenu inside another menu: call EndMenu first"));

        Entry* entry = Resolve(state, id);
        entry->BuiltFrame = GetCurrentFrame();
        entry->FrameIndex = state->_FrameCount++;
        entry->FrameNext = nullptr;
        if (state->_FrameLast) state->_FrameLast->FrameNext = entry;
        else state->_FrameFirst = entry;
        state->_FrameLast = entry;
        state->_FrameCurrent = entry;

        const bool open = DropdownMenu::IsOpen(entry->Menu);
        ButtonOptions triggerOptions = ButtonOptions{}.Ghost().SkipTabOrder();
        if (open) triggerOptions.BackgroundColor(Theme::GetColor(Theme::ColorToken::Selection));
        const ButtonResult trigger = Button(id, label, triggerOptions);
        entry->TriggerID = trigger.Box->ID;

        bool openDown = false;
        if (trigger.Box->State.KeyboardFocus != KeyboardFocusState::None)
        {
            for (Event* evt = nullptr; NextEvent(&evt);)
            {
                if (evt->Kind != EventKind::Action || evt->Semantics.Kind != Input::Semantic::Navigate) continue;
                if (evt->Semantics.DeltaY <= 0 || evt->Semantics.DeltaUnit != Input::Unit::Char) continue;
                openDown = true;
                ConsumeEvent(evt);
            }
        }

        Entry* openAtStart = state->_FrameOpenAtStart;
        if (open && (trigger.Flags & ElementResultFlag::KeyboardPressed)) DropdownMenu::Close(entry->Menu);
        else if (!open && (trigger.MousePressed(MouseButton::Left) || (trigger.Flags & ElementResultFlag::KeyboardPressed) || openDown))
            OpenFrom(state, entry, openAtStart);
        else if (!open && openAtStart && openAtStart != entry && state->_FrameMouseMoved && PointerOver(trigger.Box))
            OpenFrom(state, entry, openAtStart);

        DropdownMenu::BeginBuild(MenuID(id), entry->Menu, DropdownMenu::Params::FromResult(trigger, FlyoutCore::Anchor::Bottom), options);
        return entry->Menu;
    }

    DropdownMenu::Result EndMenu(State* state)
    {
        Entry* entry = state->_FrameCurrent;
        S_FAIL_IF(entry == nullptr, S("MenuBar::EndMenu without a matching BeginMenu"));
        state->_FrameCurrent = nullptr;

        const DropdownMenu::Result result = DropdownMenu::EndBuild(entry->Menu);
        if (result.NavigateOut != 0)
        {
            state->_FrameNavigateFrom = entry->FrameIndex;
            state->_FrameNavigateDir = result.NavigateOut;
        }
        return result;
    }

    Result EndBuild(State* state)
    {
        S_FAIL_IF(state->_FrameCurrent != nullptr, S("MenuBar::EndBuild with a menu still open: call EndMenu first"));
        Result result = MakeResult<Result>(EndContainer());

        if (state->_FrameNavigateDir != 0 && state->_FrameCount > 1)
        {
            const i32 target = ((state->_FrameNavigateFrom + state->_FrameNavigateDir) % state->_FrameCount + state->_FrameCount) % state->_FrameCount;
            Entry* from = nullptr;
            Entry* to = nullptr;
            for (Entry* entry = state->_FrameFirst; entry; entry = entry->FrameNext)
            {
                if (entry->FrameIndex == state->_FrameNavigateFrom) from = entry;
                if (entry->FrameIndex == target) to = entry;
            }
            if (from && to)
            {
                DropdownMenu::Close(from->Menu);
                SetKeyboardFocus(to->TriggerID, KeyboardFocusState::Hot);
                OpenFrom(state, to, nullptr);
            }
        }

        state->FirstTriggerID = state->_FrameFirst ? state->_FrameFirst->TriggerID : ElementID{};
        const Entry* open = OpenEntry(state);
        const bool owns = OwnsFocus(state);
        if (!open && !owns && GetKeyboardFocus().State != KeyboardFocusState::None) state->ReturnFocus = {};
        state->HadFocus = owns;

        result.OpenIndex = open ? open->FrameIndex : -1;
        result.Box->DataAs<Result>() = { state->_FrameCount, result.OpenIndex };
        return result;
    }
}
