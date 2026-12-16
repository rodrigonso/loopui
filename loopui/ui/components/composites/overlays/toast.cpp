#include "loopui/pch.h"
#include "loopui/ui/components/composites/overlays/toast.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/internal/state_pool.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/animations.h"

namespace UI::Toast
{
    namespace
    {
        constexpr u32 c_titleLimit = 128;
        constexpr u32 c_messageLimit = 512;
        constexpr u32 c_actionLimit = 48;
        constexpr u32 c_minTextCapacity = 32;
        constexpr u16 c_cardWidthDesign = 360;

        constexpr const SChar* c_kindNames[] = { S("info"), S("success"), S("warning"), S("danger") };

        static_assert((u8)Toast::Kind::Info == (u8)Chrome::Status::Info && (u8)Toast::Kind::Success == (u8)Chrome::Status::Success
                      && (u8)Toast::Kind::Warning == (u8)Chrome::Status::Warning && (u8)Toast::Kind::Danger == (u8)Chrome::Status::Danger);
        Chrome::Status StatusOf(Toast::Kind kind) { return (Chrome::Status)kind; }

        void CopyInto(SArena* arena, SString& target, SString source, u32 limit)
        {
            const u32 sourceLength = SString_IsEmpty(source) ? 0 : SString_Length(source);
            const SChar* chars = sourceLength ? SString_Cstr(source) : nullptr;
            u32 length = min(sourceLength, limit - 1);
            if (length < sourceLength && length > 0 && SChar_IsHighSurrogate(chars[length - 1])) length--;
            if (target.Data && length < target.Data->Capacity)
            {
                SString_Clear(target);
            }
            else if (length > 0)
            {
                u32 capacity = c_minTextCapacity;
                while (capacity <= length) capacity *= 2;
                target = SString_MakeEmpty(arena, min(capacity, limit));
            }
            if (length > 0) SString_InsertRange(target, 0, chars, length);
        }
    }

    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 1);
        Json::ObjectSet(arena, &value, S("count"), Json::MakeNumber(data.Count));
        return value;
    }

    Json::Value ItemResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 6);
        Json::ObjectSet(arena, &value, S("title"), CaptureString(arena, data.Title));
        Json::ObjectSet(arena, &value, S("message"), CaptureString(arena, data.Message));
        Json::ObjectSet(arena, &value, S("action"), CaptureString(arena, data.Action));
        Json::ObjectSet(arena, &value, S("kind"), Json::MakeString(arena, c_kindNames[(u32)data.Kind]));
        Json::ObjectSet(arena, &value, S("handle"), data.Handle.IsValid() ? Json::MakeNumber(data.Handle.Value) : Json::MakeNull());
        Json::ObjectSet(arena, &value, S("sticky"), Json::MakeBool(data.Sticky));
        return value;
    }

    struct State
    {
        struct Entry
        {
            Toast::Handle ID = {};
            SString Title = {};
            SString Message = {};
            SString Action = {};
            Toast::Kind Kind = Toast::Kind::Info;
            u32 DurationMs = 0;
            u64 RemainingUs = 0;
            u64 LastTickUs = 0;
            Animation::Float Presence = {};
            ElementID CardID = {};
            u8 Leaving : 1 = false;
            u8 Paused : 1 = false;
        };

        SArena* Arena = nullptr;
        Entry* Slots = nullptr;
        u32* Order = nullptr;
        u32 Capacity = 0;
        u32 SlotCapacity = 0;
        u32 Count = 0;
        u32 NextHandle = 1;

        Element* BuildRegion = nullptr;
        ElementOptions BuildCardOptions = {};
        ComponentSize BuildSize = ComponentSize::Medium;
        u16 BuildGap = 0;
        u32 BuildCount = 0;
        u32 BuildActiveSlot = 0;
        u8 BuildOpen : 1 = false;
        u8 BuildItemOpen : 1 = false;
        u8 BuildBottom : 1 = true;
        u8 BuildRight : 1 = true;
    };

    namespace
    {
        void RemoveAt(State* state, u32 orderIndex)
        {
            state->Slots[state->Order[orderIndex]].ID = {};
            for (u32 i = orderIndex + 1; i < state->Count; ++i)
            {
                state->Order[i - 1] = state->Order[i];
            }
            state->Count--;
        }

        State::Entry* Find(State* state, Toast::Handle handle)
        {
            if (!state || !handle.IsValid()) return nullptr;
            for (u32 i = 0; i < state->Count; ++i)
            {
                State::Entry& entry = state->Slots[state->Order[i]];
                if (entry.ID == handle) return &entry;
            }
            return nullptr;
        }

        void BeginLeaving(State::Entry* entry)
        {
            if (!entry || entry->Leaving) return;
            entry->Leaving = true;
            UI::RequestNextFrame(UI::FrameReason::Animation);
        }

        void Age(State* state, u64 now)
        {
            for (u32 i = 0; i < state->Count;)
            {
                State::Entry& entry = state->Slots[state->Order[i]];
                if (!entry.Leaving && entry.DurationMs > 0)
                {
                    if (entry.LastTickUs != 0 && !entry.Paused)
                    {
                        const u64 elapsed = now > entry.LastTickUs ? now - entry.LastTickUs : 0;
                        entry.RemainingUs = elapsed < entry.RemainingUs ? entry.RemainingUs - elapsed : 0;
                    }
                    entry.LastTickUs = now;
                    if (entry.RemainingUs == 0) entry.Leaving = true;
                    else if (!entry.Paused) UI::RequestFrameAfter(entry.RemainingUs);
                }

                Animation::To(&entry.Presence, entry.Leaving ? 0.0f : 1.0f, entry.Leaving ? Motion::Exit : Motion::Enter);
                if (entry.Leaving && entry.Presence.Finished && entry.Presence.Value <= 0.0f)
                {
                    RemoveAt(state, i);
                    continue;
                }
                ++i;
            }
        }

        ElementOptions FinalizeCardOptions(ElementOptions resolved, Margin margin)
        {
            resolved.Layout.FlexShrink = 0;
            resolved.Layout.Margin = margin;
            resolved.Behavior.MouseClickable = true;
            resolved.Behavior.SuppressHoverOverlay = true;
            resolved.Behavior.SuppressPressedOverlay = true;
            return resolved;
        }

        ElementOptions ResolveCardOptions(const Options& options, ComponentSize size, u16 maxWidth, Margin margin)
        {
            const ElementOptions defaults = Chrome::Surface(Chrome::SurfaceRole::Floating)
                                                .Width(SizePixels(Sp(c_cardWidthDesign)))
                                                .Height(SizeFit())
                                                .MaxWidth(SizePixels(maxWidth))
                                                .Padding(Padding(Sp(Theme::Spacing::L)))
                                                .Row()
                                                .AlignItems(AlignItems::Start)
                                                .Gap(Sp(Theme::Spacing::M))
                                                .Size(size);
            return FinalizeCardOptions(MergeElementOptions(options, defaults), margin);
        }

        bool HasKeyboardFocusWithin(ElementID cardID)
        {
            const KeyboardFocusInfo focus = GetKeyboardFocus();
            if (focus.State == KeyboardFocusState::None || !focus.TargetID.IsValid()) return false;
            for (const Element* el = GetElement(focus.TargetID); el; el = VisualParentOf(el))
            {
                if (el->ID == cardID) return true;
            }
            return false;
        }

        struct CardControls
        {
            Button::Result Action = {};
            Button::IconResult Close = {};
        };

        CardControls BuildCardContent(const Item& item, ComponentSize size)
        {
            const ComponentSize controlSize = size == ComponentSize::Large ? ComponentSize::Medium : ComponentSize::Small;
            const Chrome::Status status = StatusOf(item.Kind);
            UI::Icon(S("__icon"), Chrome::StatusIcon(status), IconOptions{}.FontColor(Chrome::StatusColor(status)).FontSize(Em(Theme::Type::Large)));

            CardControls controls = {};
            BeginContainer(S("__body"), ElementOptions{}.Width(SizeFill()).Height(SizeFit()).Column().Gap(Sp(Theme::Spacing::XS)));
            if (!SString_IsEmpty(item.Title))
            {
                Text(S("__title"), item.Title, TextOptions{}.Bold().FontColor(Theme::GetColor(Theme::ColorToken::Text)).TextWrap(TextWrap::Wrap));
            }
            if (!SString_IsEmpty(item.Message))
            {
                Text(S("__message"), item.Message,
                    TextOptions{}.FontColor(Theme::GetColor(Theme::ColorToken::TextSecondary)).TextWrap(TextWrap::Wrap));
            }
            if (!SString_IsEmpty(item.Action))
            {
                controls.Action = Button::Build(KeyedID(S("toast_action"), item.Handle.Value), item.Action,
                    Button::Options{}.Secondary().Size(controlSize).AlignSelf(AlignSelf::Start).Margin(Margin(Sp(Theme::Spacing::XS), 0, 0, 0)));
            }
            EndContainer();

            controls.Close = Button::BuildIcon(KeyedID(S("toast_close"), item.Handle.Value), Icons::Id::Close, Button::Options{}.Ghost().Size(controlSize));
            return controls;
        }
    }

    namespace
    {
        void DestroyState(State* state) { SArena_Release(state->Arena); }

        UI::Internal::StatePool<State, DestroyState> g_statePool("UI::Toast::State");
    }

    State* MakeState(u32 capacity)
    {
        State* state = g_statePool.Alloc();
        state->Capacity = max(1u, capacity);
        state->SlotCapacity = state->Capacity * 2;
        const size_t needed = (size_t)state->SlotCapacity * (sizeof(State::Entry) + sizeof(u32) + (size_t)(c_titleLimit + c_messageLimit + c_actionLimit) * sizeof(SChar)) + 8 * 1024;
        SArena* arena = SArena_Create({ .Name = "Toast", .Reserve = needed > 64 * 1024 ? needed : 64 * 1024 });
        state->Arena = arena;
        state->Slots = SArena_PushArray<State::Entry>(arena, state->SlotCapacity);
        state->Order = SArena_PushArray<u32>(arena, state->SlotCapacity);
        return state;
    }

    void ReleaseState(State* state) { g_statePool.Free(state); }

    Handle Show(State* state, const Params& params)
    {
        if (!state) return {};
        if (Count(state) >= state->Capacity)
        {
            for (u32 i = 0; i < state->Count; ++i)
            {
                State::Entry& oldest = state->Slots[state->Order[i]];
                if (oldest.Leaving) continue;
                BeginLeaving(&oldest);
                break;
            }
        }
        if (state->Count == state->SlotCapacity) RemoveAt(state, 0);

        u32 slot = 0;
        while (state->Slots[slot].ID.IsValid())
        {
            slot++;
        }

        State::Entry& entry = state->Slots[slot];
        entry.ID = Handle(state->NextHandle++);
        if (state->NextHandle == 0) state->NextHandle = 1;
        CopyInto(state->Arena, entry.Title, params.Title, c_titleLimit);
        CopyInto(state->Arena, entry.Message, params.Message, c_messageLimit);
        CopyInto(state->Arena, entry.Action, params.ActionLabel, c_actionLimit);
        entry.Kind = params.Kind;
        entry.DurationMs = params.DurationMs;
        entry.RemainingUs = (u64)params.DurationMs * 1000;
        entry.LastTickUs = 0;
        entry.CardID = {};
        entry.Leaving = false;
        entry.Paused = false;
        Animation::Snap(&entry.Presence, 0.0f);

        state->Order[state->Count++] = slot;
        UI::RequestNextFrame(UI::FrameReason::Animation);
        return entry.ID;
    }

    bool Update(State* state, Handle handle, const Params& params)
    {
        State::Entry* entry = Find(state, handle);
        if (!entry || entry->Leaving) return false;
        CopyInto(state->Arena, entry->Title, params.Title, c_titleLimit);
        CopyInto(state->Arena, entry->Message, params.Message, c_messageLimit);
        CopyInto(state->Arena, entry->Action, params.ActionLabel, c_actionLimit);
        entry->Kind = params.Kind;
        entry->DurationMs = params.DurationMs;
        entry->RemainingUs = (u64)params.DurationMs * 1000;
        entry->LastTickUs = 0;
        UI::RequestNextFrame(UI::FrameReason::Input);
        return true;
    }

    void Dismiss(State* state, Handle handle) { BeginLeaving(Find(state, handle)); }

    void Clear(State* state)
    {
        if (!state) return;
        for (u32 i = 0; i < state->Count; ++i)
        {
            BeginLeaving(&state->Slots[state->Order[i]]);
        }
    }

    u32 Count(const State* state)
    {
        if (!state) return 0;
        u32 count = 0;
        for (u32 i = 0; i < state->Count; ++i)
        {
            if (!state->Slots[state->Order[i]].Leaving) count++;
        }
        return count;
    }

    Element& Begin(const SChar* id, State* state, const Options& options)
    {
        S_FAIL_IF(!state, S("Toast::Begin requires a state"));
        S_FAIL_IF(state->BuildOpen, S("Toast::Begin called while another build is open"));

        const ComponentSize size = EffectiveComponentSize(options._Size);
        const Size32 window = GetWindowSize();
        const Edges margins = options._WindowMargins.Or(Edges(Sp(Theme::Spacing::XL)));
        const u16 gap = Sp(Theme::Spacing::M);
        const bool bottom = options._Corner == Toast::Corner::BottomRight || options._Corner == Toast::Corner::BottomLeft;
        const bool right = options._Corner == Toast::Corner::BottomRight || options._Corner == Toast::Corner::TopRight;

        Age(state, UI::GetFrameTimeUs());

        BeginFloatingLayer(Layer::Modal);

        Element& region = BeginContainer<Result>(id,
            ElementOptions{}
                .Width(SizeFill())
                .Height(SizeFill())
                .Position(Position::Absolute)
                .Padding(margins)
                .Column()
                .JustifyContent(bottom ? JustifyContent::End : JustifyContent::Start)
                .AlignItems(right ? AlignItems::End : AlignItems::Start));

        const u16 maxWidth = (u16)max(1, (i32)window.Width - (i32)margins.Left - (i32)margins.Right);
        state->BuildRegion = &region;
        state->BuildCardOptions = ResolveCardOptions(options, size, maxWidth, bottom ? Margin(gap, 0, 0, 0) : Margin(0, 0, gap, 0));
        state->BuildSize = size;
        state->BuildGap = gap;
        state->BuildCount = state->Count;
        state->BuildActiveSlot = 0;
        state->BuildOpen = true;
        state->BuildItemOpen = false;
        state->BuildBottom = bottom;
        state->BuildRight = right;
        return region;
    }

    u32 VisibleItemCount(const State* state)
    {
        S_FAIL_IF(!state || !state->BuildOpen, S("Toast::VisibleItemCount requires Begin"));
        return state->BuildCount;
    }

    Element& BeginItem(State* state, u32 index, Item* outItem, const ElementOptions& cardOptions)
    {
        S_FAIL_IF(!state || !state->BuildOpen, S("Toast::BeginItem without Toast::Begin"));
        S_FAIL_IF(state->BuildItemOpen, S("Toast: an item was left open; pair BeginItem with EndItem"));
        S_FAIL_IF(index >= state->BuildCount, S("Toast::BeginItem index outside this build"));
        const u32 slot = state->Order[state->BuildBottom ? index : state->BuildCount - 1 - index];
        State::Entry& entry = state->Slots[slot];
        state->BuildActiveSlot = slot;
        state->BuildItemOpen = true;

        const f32 presence = entry.Presence.Value;
        const Element* lastCard = GetElement(entry.CardID);
        const i32 cardHeight = lastCard ? lastCard->Geometry.BorderRect.Bottom - lastCard->Geometry.BorderRect.Top : 0;
        const i32 extent = cardHeight + state->BuildGap;

        ElementOptions slotOptions =
            ElementOptions{}.Width(SizeFit()).Column().AlignItems(state->BuildRight ? AlignItems::End : AlignItems::Start).FlexShrink(0);
        slotOptions.Layout.Height = presence >= 1.0f ? SizeFit() : SizePixels((u16)max(0, (i32)(presence * extent + 0.5f)));
        BeginContainer(KeyedID(S("__slot"), entry.ID.Value), slotOptions);

        const ElementOptions resolvedCard =
            FinalizeCardOptions(MergeElementOptions(cardOptions, state->BuildCardOptions), state->BuildCardOptions.Layout.Margin.Or(Margin{}));
        const SString title = SString_IsEmpty(entry.Title) ? SString{} : CopyFrameString(entry.Title);
        const SString message = SString_IsEmpty(entry.Message) ? SString{} : CopyFrameString(entry.Message);
        const SString action = SString_IsEmpty(entry.Action) ? SString{} : CopyFrameString(entry.Action);
        Element& card = BeginContainer<ItemResult>(KeyedID(S("toast"), entry.ID.Value), resolvedCard);
        card.DataAs<ItemResult>() = { title, message, action, entry.Kind, entry.ID, entry.DurationMs == 0 };
        if (presence < 1.0f)
        {
            card.Style.Opacity *= presence;
            card.VisualTransform.TranslateY = state->BuildBottom ? 0.0f : -(1.0f - presence) * (f32)extent;
        }

        if (outItem) *outItem = { entry.ID, title, message, action, entry.Kind, entry.DurationMs == 0, entry.Leaving != 0 };
        return card;
    }

    ItemResult EndItem(State* state)
    {
        S_FAIL_IF(!state || !state->BuildItemOpen, S("Toast::EndItem without Toast::BeginItem"));
        state->BuildItemOpen = false;

        ElementResult cardResult = EndContainer();
        EndContainer();

        State::Entry& entry = state->Slots[state->BuildActiveSlot];
        entry.CardID = cardResult.Box->ID;
        entry.Paused = cardResult.MouseOver() || HasKeyboardFocusWithin(entry.CardID);
        return MakeResult<ItemResult>(cardResult);
    }

    Result End(State* state)
    {
        S_FAIL_IF(!state || !state->BuildOpen, S("Toast::End without Toast::Begin"));
        S_FAIL_IF(state->BuildItemOpen, S("Toast: an item was left open; pair BeginItem with EndItem"));
        state->BuildOpen = false;

        state->BuildRegion->DataAs<Result>().Count = Count(state);
        state->BuildRegion = nullptr;
        Result result = MakeResult<Result>(EndContainer());
        EndFloatingLayer();
        return result;
    }

    Result Build(const SChar* id, State* state, const Options& options)
    {
        if (!state) return {};
        Begin(id, state, options);

        Handle actionToast = {};
        for (u32 i = 0; i < VisibleItemCount(state); ++i)
        {
            Item item;
            BeginItem(state, i, &item);
            const CardControls controls = BuildCardContent(item, state->BuildSize);
            EndItem(state);

            if (item.Leaving) continue;
            if (controls.Action.Activated())
            {
                actionToast = item.Handle;
                Dismiss(state, item.Handle);
            }
            else if (controls.Close.Activated())
            {
                Dismiss(state, item.Handle);
            }
        }

        Result result = End(state);
        result.ActionToast = actionToast;
        return result;
    }
}