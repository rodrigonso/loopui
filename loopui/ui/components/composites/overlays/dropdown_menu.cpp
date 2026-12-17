#include "loopui/pch.h"
#include "loopui/ui/components/composites/overlays/dropdown_menu.h"
#include "loopui/ui/components/composites/overlays/overlay_internal.h"
#include "loopui/ui/input/actions.h"
#include "loopui/ui/ui_internal.h"
#include "loopui/ui/components/controls/badge.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/divider.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/internal/state_pool.h"
#include "loopui/ui/components/internal/type_ahead.h"

namespace UI::DropdownMenu
{
    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 3);
        Json::ObjectSet(arena, &value, S("open"), Json::MakeBool(data.Open));
        Json::ObjectSet(arena, &value, S("count"), Json::MakeNumber(data.Count));
        Json::ObjectSet(arena, &value, S("cursorIndex"), Json::MakeNumber(data.CursorIndex));
        return value;
    }

    Json::Value ItemResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 5);
        Json::ObjectSet(arena, &value, S("label"), CaptureString(arena, data.Label));
        Json::ObjectSet(arena, &value, S("index"), Json::MakeNumber(data.Index));
        Json::ObjectSet(arena, &value, S("checkable"), Json::MakeBool(data.Checkable));
        Json::ObjectSet(arena, &value, S("checked"), data.Checkable ? Json::MakeBool(data.Checked) : Json::MakeNull());
        Json::ObjectSet(arena, &value, S("submenu"), Json::MakeBool(data.Submenu));
        return value;
    }

    namespace
    {
        constexpr u64 c_submenuHoverDelayUs = 200000;
        constexpr i32 c_hoverIdle = -2;
        constexpr i32 c_hoverClose = -1;

        struct OpenItem
        {
            i32 Index = -1;
            ItemRole Role = ItemRole::Normal;
            Opt<::Input::KeyChord> Shortcut = {};
            u8 Disabled : 1 = false;
            u8 Checkable : 1 = false;
            u8 Checked : 1 = false;
        };
    }

    struct State
    {
        Overlay::FlyoutState Core = {};
        State* Parent = nullptr;

        State* FirstChild = nullptr;
        State* NextSibling = nullptr;
        u64 Key = 0;
        u32 BuiltFrame = 0;

        State* OpenChild = nullptr;
        i32 TriggerIndex = -1;

        u64 HoverStartUs = 0;
        i32 HoverIntent = c_hoverIdle;

        u8 IsContextMenu : 1 = false;
        u8 SeedFirst : 1 = false;
        u8 DragArmed : 1 = false;
        u8 DragMoved : 1 = false;
        ::Input::PointerButton DragButton = ::Input::PointerButton::Left;
        Point32 DragStart = {};
        Point32 ContextAnchor = {};
        ElementID ContextOrigin = {};
        Point32 LastMousePosition = {};

        i32 CursorIndex = -1;
        i32 PendingSteps = 0;
        i8 PendingJump = 0;
        TypeAhead::State TypeAhead = {};

        Options _FrameOptions = {};
        Result _FrameResult = {};
        Element* _FrameFlyout = nullptr;
        Element* _FrameContent = nullptr;
        State* _FrameBuildingChild = nullptr;
        i32 _FrameItemCount = 0;
        u32 _FrameDecorCount = 0;
        OpenItem _FrameOpenItem = {};
        i32 _FrameKeyboardActivatedIndex = -1;
        i32 _FrameKeyboardOpenIndex = -1;
        i32 _FrameHoveredIndex = -1;
        i32 _FrameHoveredTrigger = -1;
        u16 _FrameRowMinWidth = 0;
        Chrome::RowRegion _FrameRegion = {};
        ComponentSize _FrameSize = ComponentSize::Medium;
        Rect32 _FrameAnchorRect = {};
        i8 _FrameNavigateOut = 0;
        u8 _FrameRightPressed : 1 = false;
        u8 _FrameDragReleased : 1 = false;
        u8 _FrameDragHit : 1 = false;
        u8 _FrameContentEmitted : 1 = false;
        u8 _FrameMouseMoved : 1 = false;
        u8 _FrameHasRows : 1 = false;
        u8 _FramePendingSeparator : 1 = false;
        u8 _FrameEmitted : 1 = false;
        u8 _FrameCloseSelf : 1 = false;
        u8 _FrameSkipped : 1 = false;
    };

    namespace
    {
        template <typename T> T* ActiveTarget(T* state)
        {
            while (state && state->_FrameBuildingChild) state = state->_FrameBuildingChild;
            return state;
        }

        State* RootOf(State* state)
        {
            while (state && state->Parent) state = state->Parent;
            return state;
        }

        void CloseCascade(State* state);

        void ArmDrag(State* state)
        {
            const ::Input::PointerButton buttons[] = { ::Input::PointerButton::Left, ::Input::PointerButton::Right };
            for (::Input::PointerButton button : buttons)
            {
                if (!IsMouseButtonDown(button)) continue;
                state->DragArmed = true;
                state->DragMoved = false;
                state->DragButton = button;
                state->DragStart = GetMousePosition();
                return;
            }
        }

        void CloseOpenChild(State* state)
        {
            state->HoverIntent = c_hoverIdle;

            if (State* child = state->OpenChild)
            {
                state->OpenChild = nullptr;
                CloseCascade(child);
            }
        }

        void CloseCascade(State* state)
        {
            CloseOpenChild(state);
            Overlay::Close(&state->Core);
        }

        void CloseSelf(State* state)
        {
            if (state->Parent && state->Parent->OpenChild == state) CloseOpenChild(state->Parent);
            else CloseCascade(state);
        }

        void ResetInteractionState(State* state)
        {
            CloseOpenChild(state);
            state->IsContextMenu = false;
            state->ContextOrigin = {};
            state->SeedFirst = false;
            state->DragArmed = false;
            TypeAhead::Reset(&state->TypeAhead);
            state->CursorIndex = -1;
            state->PendingSteps = 0;
            state->PendingJump = 0;
        }

        void OpenContextMenu(State* state, Point32 anchor, ElementID origin)
        {
            ResetInteractionState(state);
            Overlay::Open(&state->Core);
            state->IsContextMenu = true;
            state->ContextAnchor = anchor;
            state->ContextOrigin = origin;
        }

        void ResetCascade(State* state)
        {
            if (!state) return;
            state->HoverIntent = c_hoverIdle;
            if (State* child = state->OpenChild)
            {
                state->OpenChild = nullptr;
                ResetCascade(child);
            }
            Overlay::Reset(&state->Core);
            ResetInteractionState(state);
        }

        void OpenSubmenu(State* menu, State* child, bool fromKeyboard)
        {
            if (!child) return;

            if (menu->OpenChild != child)
            {
                CloseOpenChild(menu);
                menu->OpenChild = child;
                Overlay::Open(&child->Core);
                ResetInteractionState(child);
            }

            menu->HoverIntent = c_hoverIdle;

            if (fromKeyboard) child->SeedFirst = true;
            if (child->TriggerIndex >= 0) menu->CursorIndex = child->TriggerIndex;
        }

        State* FindEmittedChild(State* menu, i32 triggerIndex)
        {
            if (triggerIndex < 0) return nullptr;
            for (State* child = menu->FirstChild; child; child = child->NextSibling)
            {
                if (child->_FrameEmitted && child->TriggerIndex == triggerIndex) return child;
            }
            return nullptr;
        }

        Color ItemTextColor(ItemRole role)
        {
            return Theme::GetColor(role == ItemRole::Danger ? Theme::ColorToken::Danger : Theme::ColorToken::Text);
        }

        Color ItemIconColor(ItemRole role)
        {
            return Theme::GetColor(role == ItemRole::Danger ? Theme::ColorToken::Danger : Theme::ColorToken::TextSecondary);
        }

        Opt<::Input::KeyChord> ResolveShortcut(const ItemOptions& options)
        {
            if (options._Action)
            {
                Input::BindingView bindings = Input::GetBindings(options._Action);
                if (bindings.Count > 0) return bindings.Items[0].Chord;
                return {};
            }

            if (::Input::IsValidKey(options._Shortcut.Key)) return options._Shortcut;
            return {};
        }

        void FlushSeparator(State* menu)
        {
            if (menu->_FramePendingSeparator)
            {
                const u16 halfGap = Sp((u16)(c_sizeMetrics[(u32)menu->_FrameSize].Gap / 2));
                Divider(KeyedID(S("__separator"), menu->_FrameDecorCount++), DividerOptions{}.Width(SizeFit()).Margin(Margin(halfGap, 0)));
            }
            menu->_FramePendingSeparator = false;
            menu->_FrameHasRows = true;
        }
    }

    namespace
    {
        void DestroyState(State* state)
        {
            for (State* child = state->FirstChild; child;)
            {
                State* next = child->NextSibling;
                ReleaseState(child);
                child = next;
            }
            Overlay::Reset(&state->Core);
        }

        UI::Internal::StatePool<State, DestroyState> g_statePool("UI::DropdownMenu::State");
    }

    State* MakeState()
    {
        State* state = g_statePool.Alloc();

        state->TriggerIndex = state->CursorIndex = state->_FrameKeyboardActivatedIndex = state->_FrameKeyboardOpenIndex =
            state->_FrameHoveredIndex = state->_FrameHoveredTrigger = -1;
        state->_FrameOpenItem = {};
        state->HoverIntent = c_hoverIdle;
        return state;
    }

    void ReleaseState(State* state) { g_statePool.Free(state); }

    bool IsOpen(const State* state) { return state && Overlay::IsOpen(&state->Core); }
    bool IsShowing(const State* state) { return state && Overlay::IsShowing(&state->Core); }

    void Open(State* state)
    {
        if (!state || Overlay::IsShowing(&state->Core)) return;
        Overlay::Open(&state->Core);
        ResetInteractionState(state);
        state->SeedFirst = IsKeyboardModality();
        ArmDrag(state);
    }

    void Close(State* state)
    {
        if (!state) return;
        CloseCascade(state);
    }

    void Reset(State* state)
    {
        if (!state) return;
        ResetCascade(state);
    }

    bool ContainsPoint(const State* state, Point32 point)
    {
        for (const State* menu = state; menu; menu = menu->OpenChild)
        {
            Rect32 rect = Overlay::PanelRect(&menu->Core);
            if (point.X >= rect.Left && point.X < rect.Right && point.Y >= rect.Top && point.Y < rect.Bottom)
            {
                return true;
            }
        }
        return false;
    }

    void OpenAtMouse(State* state)
    {
        if (!state) return;
        OpenContextMenu(state, GetMousePosition(), UI::Internal::PointerOrigin(::Input::PointerButton::Right));
        ArmDrag(state);
    }

    void HandleContextMenu(State* state, const ElementResult& trigger)
    {
        if (!state || !trigger.Box || trigger.Box->Behavior.Disabled) return;
        if (trigger.MouseClicked(::Input::PointerButton::Right))
        {
            OpenAtMouse(state);
            return;
        }
        if (trigger.KeyboardFocus == KeyboardFocusState::None || !Input::Use(Input::Builtins::ContextMenu)) return;
        UI::Internal::SetInputModality(UI::Internal::InputModality::Keyboard);
        const Rect32 rect = Overlay::ScreenRect(trigger.Box);
        OpenContextMenu(state, { rect.Left, rect.Bottom }, GetKeyboardFocus().TargetID);
        state->SeedFirst = true;
    }

    bool AcceptsContent(const State* state)
    {
        const State* menu = ActiveTarget(state);
        return menu && Overlay::AcceptsContent(&menu->Core);
    }

    i32 Cursor(const State* state)
    {
        const State* menu = ActiveTarget(state);
        return menu ? menu->CursorIndex : -1;
    }

    void SetCursor(State* state, i32 index)
    {
        State* menu = ActiveTarget(state);
        if (!menu) return;
        menu->CursorIndex = index >= 0 ? index : -1;
    }

    Params Params::FromElement(const Element* element, Overlay::Anchor direction)
    {
        Params params = {};
        params.AnchorRect = Overlay::ScreenRect(element);
        params.Direction = direction;
        return params;
    }

    Params Params::FromResult(const ElementResult& result, Overlay::Anchor direction) { return FromElement(result.Box, direction); }

    namespace
    {
        void BeginMenuFrame(State* menu, const Options& options)
        {
            menu->_FrameOptions = options;
            menu->_FrameResult = {};
            menu->_FrameResult.IsOpen = Overlay::IsOpen(&menu->Core);
            menu->_FrameContent = nullptr;
            menu->_FrameFlyout = nullptr;
            menu->_FrameBuildingChild = nullptr;
            menu->_FrameItemCount = 0;
            menu->_FrameDecorCount = 0;
            menu->_FrameOpenItem = {};
            menu->_FrameKeyboardActivatedIndex = -1;
            menu->_FrameKeyboardOpenIndex = -1;
            menu->_FrameHoveredIndex = -1;
            menu->_FrameHoveredTrigger = -1;
            menu->_FrameContentEmitted = false;
            menu->_FrameHasRows = false;
            menu->_FramePendingSeparator = false;
            menu->_FrameCloseSelf = false;
            menu->_FrameNavigateOut = 0;
            menu->_FrameRightPressed = false;
            menu->_FrameDragReleased = false;
            menu->_FrameDragHit = false;
            if (menu->DragArmed)
            {
                const Point32 mouse = GetMousePosition();
                const i32 dx = mouse.X - menu->DragStart.X;
                const i32 dy = mouse.Y - menu->DragStart.Y;
                if (dx * dx + dy * dy > 16) menu->DragMoved = true;
                menu->_FrameDragReleased = !IsMouseButtonDown(menu->DragButton);
            }

            for (State* child = menu->FirstChild; child; child = child->NextSibling) child->_FrameEmitted = false;

            Point32 mouse = GetMousePosition();
            menu->_FrameMouseMoved = (mouse.X != menu->LastMousePosition.X) || (mouse.Y != menu->LastMousePosition.Y);
            menu->LastMousePosition = mouse;
        }

        Element& BeginMenuPanel(const SChar* id, State* menu, Rect32 anchorRect, Overlay::Anchor anchor)
        {
            const Options& options = menu->_FrameOptions;
            bool beside = Overlay::IsBesideAnchor(anchor);

            ComponentSize size = EffectiveComponentSize(options._Size);
            menu->_FrameSize = size;

            Overlay::FlyoutOptions flyoutOptions = options.WithDefaults(Overlay::SurfaceDefaults(size).Column().Gap(0).ClipChildren());

            i32 anchorWidth = beside ? 0 : max(0, anchorRect.Right - anchorRect.Left);
            u16 minWidth = options._PanelMinWidth.Or((u16)max(anchorWidth, (i32)Overlay::DefaultMinWidth()));
            u16 maxWidth = options._PanelMaxWidth.Or((u16)max((i32)minWidth, (i32)Overlay::DefaultMaxWidth()));

            Overlay::FlyoutParams coreParams = {};
            coreParams.AnchorRect = anchorRect;
            coreParams.Anchor = anchor;
            coreParams.MinWidth = minWidth;
            coreParams.MaxWidth = maxWidth;
            coreParams.MaxHeight = options._PanelMaxHeight;
            coreParams.Gap = (menu->IsContextMenu || beside) ? (u16)0 : Sp(Theme::Spacing::XS);
            coreParams.ViewportInset = Sp(Theme::Spacing::S);
            const Border border = flyoutOptions.Layout.Border.Or(Border{});
            const auto bounds = Overlay::ResolvePlacement(coreParams, {});
            menu->_FrameRegion = Chrome::InsetRegion(flyoutOptions, bounds.MaxWidth, bounds.MaxHeight);
            const Padding padding = menu->_FrameRegion.Insets;
            flyoutOptions.Padding(padding);
            const i32 inset = border.Left + border.Right + padding.Left + padding.Right;
            menu->_FrameRowMinWidth = (u16)max(1, bounds.MinWidth - inset);
            coreParams.ScrollWhenConstrained = true;
            coreParams.Backdrop = menu->Parent == nullptr;
            const bool focusContent = options._FocusContent && options.Behavior.KeyboardFocusable.Or(true);
            coreParams.Focus.Navigation = FocusScopeNavigation::DismissOnTab;
            if (menu->Parent || menu->ContextOrigin.IsValid()) coreParams.Focus.Mode = FocusScopeMode::Transient;
            coreParams.Focus.Origin = menu->ContextOrigin;

            Element& flyout = Overlay::BeginFlyout(id, &menu->Core, coreParams, flyoutOptions, ElementTypeOf<Result>);
            flyout.DataAs<Result>() = { IsOpen(menu), 0, menu->CursorIndex };
            menu->_FrameFlyout = &flyout;
            menu->_FrameAnchorRect = anchorRect;

            if (Overlay::WasDismissed(&menu->Core)) CloseSelf(menu);
            else if (menu->OpenChild && Overlay::IsClosing(&menu->Core)) CloseOpenChild(menu);

            if (!Overlay::AcceptsContent(&menu->Core)) return flyout;

            ElementOptions contentOptions = ElementOptions{}
                                                .Width(SizeFill())
                                                .Height(SizeFit())
                                                .Column()
                                                .AlignItems(AlignItems::Stretch)
                                                .AlignContent(AlignContent::Start);
            if (focusContent)
            {
                contentOptions.KeyboardActivatable()
                    .Clickable()
                    .SuppressKeyboardFocusRing(options.Behavior.SuppressKeyboardFocusRing.Or(true));
            }

            Element& content = MakeElement(S("__dm_content"), contentOptions);
            BeginParent(&content);

            menu->_FrameContent = &content;
            menu->_FrameContentEmitted = true;

            if (focusContent && Overlay::IsFreshOpen(&menu->Core))
            {
                SetKeyboardFocus(content.ID);
            }

            if (focusContent && content.State.IsKeyboardActive())
            {
                bool sawText = false;
                for (const KeyboardOp& op : TakeKeyboardInput(&content))
                {
                    if (op.Kind == KeyboardOpKind::Navigate)
                    {
                        const Input::NavigateInfo& nav = op.Navigate;
                        if (nav.DeltaY != 0 && nav.DeltaUnit == Input::Unit::Char)
                        {
                            menu->PendingSteps += nav.DeltaY > 0 ? 1 : -1;
                        }
                        else if (nav.DeltaX != 0 && nav.DeltaUnit == Input::Unit::Char)
                        {
                            if (nav.DeltaX > 0)
                            {
                                menu->_FrameKeyboardOpenIndex = menu->CursorIndex;
                                menu->_FrameRightPressed = true;
                            }
                            else if (menu->Parent) menu->_FrameCloseSelf = true;
                            else menu->_FrameNavigateOut = -1;
                        }
                        else if (nav.DeltaUnit == Input::Unit::Document || (nav.DeltaUnit == Input::Unit::Line && nav.DeltaX != 0))
                        {
                            menu->PendingJump = (i8)(((nav.DeltaY != 0) ? nav.DeltaY : nav.DeltaX) < 0 ? -1 : 1);
                            menu->PendingSteps = 0;
                        }
                    }
                    else if (op.Kind == KeyboardOpKind::Text)
                    {
                        sawText = true;
                    }
                    else if (menu->CursorIndex >= 0
                        && (op.Kind == KeyboardOpKind::Submit
                            || (op.Kind == KeyboardOpKind::Space && !sawText && !TypeAhead::IsActive(menu->TypeAhead))))
                    {
                        menu->_FrameKeyboardActivatedIndex = menu->CursorIndex;
                    }
                }
            }

            menu->_FrameResult.CursorIndex = menu->CursorIndex;
            return flyout;
        }

        void ResolveSubmenuHover(State* menu)
        {
            bool pointerActive = menu->_FrameMouseMoved || menu->HoverIntent != c_hoverIdle;
            i32 openIndex = menu->OpenChild ? menu->OpenChild->TriggerIndex : -1;
            const bool inOpenChild = menu->OpenChild && ContainsPoint(menu->OpenChild, menu->LastMousePosition);
            if (inOpenChild && menu->_FrameMouseMoved && menu->CursorIndex != openIndex)
            {
                menu->CursorIndex = openIndex;
                UI::RequestNextFrame(UI::FrameReason::Input);
            }

            i32 intent = c_hoverIdle;
            if (pointerActive)
            {
                if (menu->_FrameHoveredTrigger >= 0 && menu->_FrameHoveredTrigger != openIndex)
                {
                    intent = menu->_FrameHoveredTrigger;
                }
                else if (menu->OpenChild && menu->_FrameHoveredIndex >= 0 && menu->_FrameHoveredIndex != openIndex && !inOpenChild)
                {
                    intent = c_hoverClose;
                }
            }

            const u64 now = UI::GetFrameTimeUs();
            if (intent != menu->HoverIntent)
            {
                menu->HoverIntent = intent;
                menu->HoverStartUs = now;
            }
            if (intent == c_hoverIdle) return;

            const u64 elapsed = now - menu->HoverStartUs;
            if (elapsed < c_submenuHoverDelayUs)
            {
                UI::RequestFrameAfter(c_submenuHoverDelayUs - elapsed);
                return;
            }

            menu->HoverIntent = c_hoverIdle;

            if (intent == c_hoverClose) CloseOpenChild(menu);
            else OpenSubmenu(menu, FindEmittedChild(menu, intent), false);
        }

        struct MenuRows
        {
            SString* Labels = nullptr;
            i32* Indices = nullptr;
            ElementID* IDs = nullptr;
            i32 Count = 0;
        };

        SString MenuLabelAt(i64 index, void* context) { return static_cast<MenuRows*>(context)->Labels[index]; }

        MenuRows CollectEnabledRows(State* menu)
        {
            MenuRows rows = {};
            const i32 capacity = max(menu->_FrameItemCount, 1);
            rows.Labels = SArena_PushArrayRaw<SString>(GetArena(), (size_t)capacity);
            rows.Indices = SArena_PushArrayRaw<i32>(GetArena(), (size_t)capacity);
            rows.IDs = SArena_PushArrayRaw<ElementID>(GetArena(), (size_t)capacity);
            for (Element* row = FirstChildOf(menu->_FrameContent); row && rows.Count < capacity; row = NextSiblingOf(row))
            {
                if (!row->Is<ItemResult>() || row->Behavior.Disabled) continue;
                const ItemResult::Data& data = row->DataAs<ItemResult>();
                rows.Labels[rows.Count] = data.Label;
                rows.Indices[rows.Count] = data.Index;
                rows.IDs[rows.Count++] = row->ID;
            }
            return rows;
        }

        i32 PositionOf(const MenuRows& rows, i32 index)
        {
            for (i32 i = 0; i < rows.Count; i++)
            {
                if (rows.Indices[i] == index) return i;
            }
            return -1;
        }

        i32 StepCursor(const MenuRows& rows, i32 cursor, i32 direction)
        {
            if (cursor < 0) return direction > 0 ? rows.Indices[0] : rows.Indices[rows.Count - 1];
            if (direction > 0)
            {
                for (i32 i = 0; i < rows.Count; i++)
                {
                    if (rows.Indices[i] > cursor) return rows.Indices[i];
                }
                return rows.Indices[0];
            }
            for (i32 i = rows.Count - 1; i >= 0; i--)
            {
                if (rows.Indices[i] < cursor) return rows.Indices[i];
            }
            return rows.Indices[rows.Count - 1];
        }

        void ResolveCursor(State* menu, bool typedText)
        {
            const bool seed = menu->SeedFirst && menu->CursorIndex < 0;
            if (!typedText && !seed && menu->PendingSteps == 0 && menu->PendingJump == 0) return;

            MenuRows rows = CollectEnabledRows(menu);
            const i32 before = menu->CursorIndex;
            i32 cursor = before;
            if (rows.Count > 0)
            {
                if (seed) cursor = rows.Indices[0];
                if (menu->PendingJump != 0) cursor = menu->PendingJump < 0 ? rows.Indices[0] : rows.Indices[rows.Count - 1];
                for (i32 step = menu->PendingSteps; step != 0; step += step > 0 ? -1 : 1) cursor = StepCursor(rows, cursor, step > 0 ? 1 : -1);
                if (typedText)
                {
                    const i64 found = TypeAhead::Find(menu->TypeAhead, rows.Count, PositionOf(rows, cursor), MenuLabelAt, &rows);
                    if (found >= 0) cursor = rows.Indices[found];
                }
            }
            menu->SeedFirst = false;
            menu->PendingSteps = 0;
            menu->PendingJump = 0;
            if (cursor == before) return;

            menu->CursorIndex = cursor;
            const i32 position = PositionOf(rows, cursor);
            if (position >= 0 && menu->_FrameFlyout) ScrollIntoView(rows.IDs[position], menu->_FrameFlyout->ID);
            UI::RequestNextFrame(UI::FrameReason::Input);
        }

        Result EndMenuPanel(State* menu)
        {
            S_FAIL_IF(menu->_FrameOpenItem.Index >= 0, S("DropdownMenu: missing EndItem"));
            if (menu->_FrameContentEmitted)
            {
                EndParent();
                const ElementResult contentResult = ResultFromElement(menu->_FrameContent);
                bool typedText = false;
                for (const KeyboardOp& op : contentResult.Keyboard)
                {
                    if (op.Kind == KeyboardOpKind::Text) typedText |= TypeAhead::Feed(&menu->TypeAhead, op.Text);
                }
                ResolveCursor(menu, typedText);

                if (menu->OpenChild && !menu->OpenChild->_FrameEmitted) CloseOpenChild(menu);

                if (menu->_FrameRightPressed && !FindEmittedChild(menu, menu->CursorIndex)) RootOf(menu)->_FrameNavigateOut = 1;

                ResolveSubmenuHover(menu);
            }

            if (menu->DragArmed && menu->_FrameDragReleased)
            {
                const Rect32& anchor = menu->_FrameAnchorRect;
                const Point32 mouse = GetMousePosition();
                const bool overAnchor = mouse.X >= anchor.Left && mouse.X < anchor.Right && mouse.Y >= anchor.Top && mouse.Y < anchor.Bottom;
                if (menu->DragMoved && !menu->_FrameDragHit && !overAnchor && !ContainsPoint(menu, mouse)) Close(menu);
                menu->DragArmed = false;
            }

            Overlay::FlyoutResult coreResult = Overlay::EndFlyout(&menu->Core);
            static_cast<ElementResult&>(menu->_FrameResult) = coreResult;
            menu->_FrameResult.IsOpen = coreResult.IsOpen;
            menu->_FrameResult.Closed = coreResult.Closed;
            menu->_FrameResult.NavigateOut = menu->_FrameNavigateOut;
            coreResult.Box->DataAs<Result>() = { IsOpen(menu), menu->_FrameItemCount, menu->CursorIndex };
            menu->_FrameResult.CursorIndex = menu->CursorIndex;

            if (coreResult.Closed)
            {
                ResetInteractionState(menu);
                menu->_FrameResult.CursorIndex = -1;
            }

            if (menu->_FrameCloseSelf) CloseSelf(menu);

            return menu->_FrameResult;
        }
    }

    Element& Begin(const SChar* id, State* state, const Params& params, const Options& options)
    {
        S_FAIL_IF(id == nullptr);

        BeginMenuFrame(state, options);

        Rect32 anchorRect = params.AnchorRect;
        if (state->IsContextMenu)
        {
            anchorRect = { state->ContextAnchor.X, state->ContextAnchor.Y, state->ContextAnchor.X, state->ContextAnchor.Y };
        }

        return BeginMenuPanel(id, state, anchorRect, params.Direction);
    }

    Result End(State* state)
    {
        S_FAIL_IF(state->_FrameBuildingChild != nullptr, S("DropdownMenu::End with a submenu still open"));
        return EndMenuPanel(state);
    }

    Element& BeginItem(const SChar* id, State* state, const ItemOptions& options)
    {
        State* menu = ActiveTarget(state);
        S_FAIL_IF(!menu->_FrameContentEmitted,
            S("DropdownMenu::BeginItem while the menu is closed: guard it with DropdownMenu::AcceptsContent, or use BuildItem"));

        S_FAIL_IF(menu->_FrameOpenItem.Index >= 0, S("DropdownMenu: missing EndItem"));
        i32 itemIndex = menu->_FrameItemCount++;
        FlushSeparator(menu);

        menu->_FrameOpenItem = {
            .Index = itemIndex,
            .Role = options._Role,
            .Shortcut = ResolveShortcut(options),
            .Disabled = options.Behavior.Disabled.Or(false),
            .Checkable = options._Checkable,
            .Checked = options._Checked,
        };

        const ComponentSize specSize = options._Size.Or(menu->_FrameSize);
        const Size defaultHeight = ControlMinHeight(specSize);
        const Size height = options.Layout.Height.Or(defaultHeight);
        const f32 rowHeight = height.Kind == SizeKind::Pixels ? height.Value : defaultHeight.Value;
        auto region = menu->_FrameRegion;
        region.FitRows(rowHeight);
        const u16 extra = region.Insets.Left - menu->_FrameRegion.Insets.Left;
        const BorderRadius corners = options.Style.BorderRadius.Or(BorderRadius(region.RowRadius(rowHeight)));

        const bool isCursor = itemIndex == menu->CursorIndex;

        ElementOptions rowDefaults = ElementOptions{}
                                         .Width(SizeFit())
                                         .Height(height)
                                         .Margin(Margin(extra))
                                         .MinWidth(SizePixels((u16)max(1, menu->_FrameRowMinWidth - 2 * extra)))
                                         .MaxWidth(SizePixels(region.MaxWidth))
                                         .Row()
                                         .AlignItems(AlignItems::Center)
                                         .Padding(Chrome::RowPadding(corners, rowHeight, CollectionItemPadding().Top))
                                         .Gap(CollectionItemGap())
                                         .BackgroundColor(isCursor ? Theme::GetColor(Theme::ColorToken::Selection) : Color{})
                                         .Selected(isCursor)
                                         .BorderRadius(corners)
                                         .Hoverable()
                                         .Clickable();

        Element& row = BeginContainer<ItemResult>(id, options.WithDefaults(rowDefaults));
        row.DataAs<ItemResult>() = { {}, itemIndex, options._Checkable != 0, options._Checked != 0 };

        if (options._Icon) Icon(S("__icon"), options._Icon, IconOptions{}.FontColor(ItemIconColor(options._Role)));

        return row;
    }

    namespace
    {
        ItemResult FinishItem(State* menu, bool isTrigger)
        {
            S_FAIL_IF(menu->_FrameOpenItem.Index < 0, S("DropdownMenu: EndItem without BeginItem"));
            const OpenItem item = menu->_FrameOpenItem;
            menu->_FrameOpenItem = {};

            bool trailingPushed = false;
            auto trailingMargin = [&trailingPushed]
            {
                if (trailingPushed) return Margin{};
                trailingPushed = true;
                return Margin(0, 0, 0, MarginAuto);
            };

            if (!isTrigger && item.Shortcut)
            {
                Badge::BuildHotKey(S("__shortcut"), *item.Shortcut, Badge::Options{}.Margin(trailingMargin()).Small());
            }

            if (item.Checkable)
            {
                Icon(S("__check"), IconId::Checkmark,
                    IconOptions{}.FontColor(ItemTextColor(item.Role)).Opacity(item.Checked ? 1.0f : 0.0f).Margin(trailingMargin()));
            }

            if (isTrigger)
            {
                Icon(S("__submenu_icon"), IconId::ChevronRight,
                    IconOptions{}.FontColor(ItemIconColor(item.Role)).FontSize(Em(Theme::Type::Caption)).Margin(trailingMargin()));
            }

            ElementResult elementResult = EndContainer();
            elementResult.Box->DataAs<ItemResult>().Submenu = isTrigger;
            State* root = RootOf(menu);
            const bool dragOver = root->DragArmed && !item.Disabled && Overlay::Internal::PointerOver(elementResult.Box);
            if (dragOver)
            {
                root->_FrameDragHit = true;
                if (root->_FrameDragReleased && root->DragMoved) elementResult.Flags |= ElementResultFlag::LeftClicked;
            }
            bool mouseClicked = elementResult.Activated();

            if ((elementResult.Hovering() || dragOver) && !item.Disabled)
            {
                if (menu->_FrameMouseMoved) menu->CursorIndex = item.Index;
                menu->_FrameHoveredIndex = item.Index;
                if (isTrigger) menu->_FrameHoveredTrigger = item.Index;
            }

            ItemResult result = MakeResult<ItemResult>(elementResult);
            result.Index = item.Index;

            bool keyboardActivated = !item.Disabled && item.Index >= 0 && item.Index == menu->_FrameKeyboardActivatedIndex;
            if (keyboardActivated)
            {
                result.Flags |= ElementResultFlag::KeyboardPressed;
            }

            result.IsCursor = (item.Index == menu->CursorIndex);

            if (isTrigger) return result;

            if (mouseClicked || keyboardActivated) Close(RootOf(menu));
            if (result.Activated()) menu->_FrameResult.ActivatedIndex = item.Index;

            return result;
        }

        State* ResolveChild(State* menu, const SChar* id)
        {
            const u64 key = Hash64Chars(id, SStr_Length(id));
            const u32 frame = GetCurrentFrame();
            State* spare = nullptr;
            for (State* child = menu->FirstChild; child; child = child->NextSibling)
            {
                if (child->Key == key)
                {
                    child->BuiltFrame = frame;
                    return child;
                }
                if (!spare && child->BuiltFrame + 1 < frame && child != menu->OpenChild && !Overlay::IsShowing(&child->Core)) spare = child;
            }

            State* child = spare;
            if (child) ResetInteractionState(child);
            else
            {
                child = MakeState();
                child->Parent = menu;
                child->NextSibling = menu->FirstChild;
                menu->FirstChild = child;
            }
            child->Key = key;
            child->BuiltFrame = frame;
            child->TriggerIndex = -1;
            return child;
        }
    }

    ItemResult EndItem(State* state) { return FinishItem(ActiveTarget(state), false); }

    namespace
    {
        void BeginLabelledItem(const SChar* id, State* menu, SString label, const ItemOptions& options)
        {
            BeginItem(id, menu, options).DataAs<ItemResult>().Label = CopyFrameString(label);
            Text(S("__label"), label,
                TextOptions::Of(options)
                    .FontColor(options.Text.FontColor.Or(ItemTextColor(options._Role)))
                    .TextOverflow(options.Text.Overflow.Or(Renderer::TextOverflow::Ellipsis)));
        }
    }

    ItemResult BuildItem(const SChar* id, State* state, SString label, const ItemOptions& options)
    {
        State* menu = ActiveTarget(state);
        if (!menu->_FrameContentEmitted) return {};
        BeginLabelledItem(id, menu, label, options);
        return EndItem(state);
    }

    void BeginSubmenu(const SChar* id, State* state, SString label, const ItemOptions& options)
    {
        S_FAIL_IF(id == nullptr);

        State* menu = ActiveTarget(state);
        if (!menu->_FrameContentEmitted)
        {
            State* child = ResolveChild(menu, id);
            BeginMenuFrame(child, menu->_FrameOptions);
            child->_FrameSkipped = true;
            menu->_FrameBuildingChild = child;
            return;
        }

        BeginLabelledItem(id, menu, label, options);
        ItemResult row = FinishItem(menu, true);

        State* child = ResolveChild(menu, id);
        child->TriggerIndex = row.Index;
        child->_FrameEmitted = true;

        bool disabled = options.Behavior.Disabled.Or(false);
        bool fromKeyboard = !disabled && row.Index >= 0
                            && (row.Index == menu->_FrameKeyboardOpenIndex || !!(row.Flags & ElementResultFlag::KeyboardPressed));
        if (fromKeyboard || (!disabled && row.MouseClicked(::Input::PointerButton::Left)))
        {
            OpenSubmenu(menu, child, fromKeyboard);
        }

        Rect32 anchor = Overlay::ScreenRect(row.Box);
        const Border border = menu->_FrameFlyout->Layout.Border;
        const Padding padding = menu->_FrameRegion.Insets;
        anchor.Left -= border.Left + padding.Left + row.Box->Layout.Margin.Left;
        anchor.Right += border.Right + padding.Right + row.Box->Layout.Margin.Right;
        anchor.Top -= border.Top + padding.Top;

        BeginMenuFrame(child, menu->_FrameOptions);
        BeginMenuPanel(KeyedID(S("__submenu"), row.Box->ID.Value), child, anchor, Overlay::Anchor::Right);

        menu->_FrameBuildingChild = child;
    }

    Result EndSubmenu(State* state)
    {
        State* child = ActiveTarget(state);
        S_FAIL_IF(child->Parent == nullptr, S("DropdownMenu::EndSubmenu without a matching BeginSubmenu"));

        State* menu = child->Parent;
        const Result result = child->_FrameSkipped ? Result{} : EndMenuPanel(child);
        child->_FrameSkipped = false;
        menu->_FrameBuildingChild = nullptr;
        return result;
    }

    void Separator(State* state)
    {
        State* menu = ActiveTarget(state);
        if (!menu->_FrameContentEmitted) return;
        menu->_FramePendingSeparator = menu->_FrameHasRows;
    }

    void SectionHeader(State* state, SString label)
    {
        State* menu = ActiveTarget(state);
        if (!menu->_FrameContentEmitted) return;
        FlushSeparator(menu);
        const f32 height = ControlMinHeight(menu->_FrameSize).Value;
        const Padding pad = Chrome::RowPadding(menu->_FrameRegion.RowRadius(height), height, Sp(Theme::Spacing::XXS / 2));

        BeginContainer(KeyedID(S("__section"), menu->_FrameDecorCount++), ElementOptions{}
                                    .Width(SizeFit())
                                    .Height(SizeFit())
                                    .MaxWidth(SizePixels(menu->_FrameRegion.MaxWidth))
                                    .Padding(pad));

        Text(S("__label"), label, TextOptions{}
                        .FontColor(Theme::GetColor(Theme::ColorToken::TextSecondary))
                        .FontSize(Em(Theme::Type::Small))
                        .TextOverflow(Renderer::TextOverflow::Ellipsis).TextWrap(TextWrap::NoWrap));

        EndContainer();
    }
}
