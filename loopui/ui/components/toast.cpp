#include "loopui/pch.h"
#include "loopui/ui/components/toast.h"
#include "loopui/ui/components/container.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/chrome.h"
#include "loopui/ui/components/text/text.h"
#include "loopui/ui/components/button.h"
#include "loopui/ui/components/icon.h"
#include "loopui/ui/animations.h"
#include "loopui/runtime/runtime.h"

namespace UI::Toast
{
    namespace
    {
        // The most each text keeps, terminator included.
        constexpr u32 c_titleLimit = 128;
        constexpr u32 c_messageLimit = 512;
        constexpr u32 c_actionLimit = 48;
        constexpr u32 c_minTextCapacity = 32;
        constexpr u16 c_cardWidthDesign = 360;

        constexpr const SChar* c_kindNames[] = { S("info"), S("success"), S("warning"), S("danger") };

        static_assert((u8)Toast::Kind::Info == (u8)Chrome::Status::Info && (u8)Toast::Kind::Success == (u8)Chrome::Status::Success
                      && (u8)Toast::Kind::Warning == (u8)Chrome::Status::Warning && (u8)Toast::Kind::Danger == (u8)Chrome::Status::Danger);
        Chrome::Status StatusOf(Toast::Kind kind) { return (Chrome::Status)kind; }

        // Copies as much of `source` as `limit` holds, never ending on half a surrogate pair. `target`
        // is made on first use and remade, in powers of two up to `limit`, only for a longer text:
        // slots are reused, so each settles at the size of the longest text it has held.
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
    } // namespace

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
        Json::ObjectSet(arena, &value, S("handle"), data.Handle ? Json::MakeNumber(data.Handle) : Json::MakeNull());
        Json::ObjectSet(arena, &value, S("sticky"), Json::MakeBool(data.Sticky));
        return value;
    }

    struct State
    {
        struct Entry
        {
            Toast::Handle ID = 0; // zero while the slot is free
            SString Title = {};
            SString Message = {};
            SString Action = {};
            Toast::Kind Kind = Toast::Kind::Info;
            u32 DurationMs = 0;
            u64 RemainingUs = 0;
            u64 LastTickUs = 0;
            AnimFloat Presence = {};
            ElementID CardID = 0;
            u8 Leaving : 1 = false;
            u8 Paused : 1 = false; // hovered or focused when last built
        };

        SArena* Arena = nullptr; // holds the entries' text, made as toasts need it
        Entry* Slots = nullptr;
        u32* Order = nullptr; // indices into Slots, oldest first
        u32 Capacity = 0;
        u32 Count = 0;
        Toast::Handle NextHandle = 1;
    };

    namespace
    {
        void RemoveAt(State* state, u32 orderIndex)
        {
            state->Slots[state->Order[orderIndex]].ID = 0;
            for (u32 i = orderIndex + 1; i < state->Count; ++i)
            {
                state->Order[i - 1] = state->Order[i];
            }
            state->Count--;
        }

        State::Entry* Find(State* state, Toast::Handle handle)
        {
            if (!state || handle == 0) return nullptr;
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
            Runtime::RequestNextFrame(Runtime::FrameReason::Animation);
        }

        // Counts down each toast's time, then retires the ones done leaving.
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
                    else if (!entry.Paused) Runtime::RequestFrameAfter(entry.RemainingUs);
                }

                Animate(&entry.Presence, entry.Leaving ? 0.0f : 1.0f, entry.Leaving ? Motion::Exit : Motion::Enter);
                if (entry.Leaving && entry.Presence.Finished && entry.Presence.Value <= 0.0f)
                {
                    RemoveAt(state, i);
                    continue;
                }
                ++i;
            }
        }

        ElementOptions ResolveCardOptions(const Options& options, ComponentSize size, u16 maxWidth, Margin margin)
        {
            const ElementOptions defaults = Chrome::Surface(Chrome::SurfaceRole::Floating)
                                                .Width(SizePixels(Sp(c_cardWidthDesign)))
                                                .Height(SizeFit())
                                                .MaxWidth(SizePixels(maxWidth))
                                                .Padding(Padding(Sp(Theme::Spacing::L)))
                                                .Gap(Sp(Theme::Spacing::M))
                                                .Size(size);
            ElementOptions resolved = MergeElementOptions(options, defaults);
            resolved.Layout.Direction = Direction::Horizontal;
            resolved.Layout.AlignItems = AlignItems::Start;
            resolved.Layout.FlexShrink = 0;
            resolved.Layout.Margin = margin;
            // Takes the pointer so clicks land on the toast rather than what it covers, and so
            // hovering it can pause its timer.
            resolved.Behavior.MouseClickable = true;
            resolved.Behavior.SuppressHoverOverlay = true;
            resolved.Behavior.SuppressPressedOverlay = true;
            return resolved;
        }

        struct CardControls
        {
            ButtonResult Action = {};
            IconButtonResult Close = {};
        };

        // The status icon, the text and action button beside it, then the close button.
        CardControls BuildCardContent(const State::Entry& entry, ComponentSize size)
        {
            const ComponentSize controlSize = size == ComponentSize::Large ? ComponentSize::Medium : ComponentSize::Small;
            const Chrome::Status status = StatusOf(entry.Kind);
            UI::Icon(S("__icon"), Chrome::StatusIcon(status), IconOptions{}.FontColor(Chrome::StatusColor(status)).FontSize(Em(Theme::Type::Large)));

            CardControls controls = {};
            BeginContainer(S("__body"), ElementOptions{}.Width(SizeFill()).Height(SizeFit()).Vertical().Gap(Sp(Theme::Spacing::XS)));
            if (!SString_IsEmpty(entry.Title))
            {
                Text(S("__title"), entry.Title, TextOptions{}.Bold().FontColor(Theme::GetColor(Theme::ColorToken::Text)).TextWrap(TextWrap::Wrap));
            }
            if (!SString_IsEmpty(entry.Message))
            {
                Text(S("__message"), entry.Message,
                    TextOptions{}.FontColor(Theme::GetColor(Theme::ColorToken::TextSecondary)).TextWrap(TextWrap::Wrap));
            }
            if (!SString_IsEmpty(entry.Action))
            {
                controls.Action = Button(KeyedID(S("toast_action"), entry.ID), entry.Action,
                    ButtonOptions{}.Secondary().Size(controlSize).AlignSelf(AlignSelf::Start).Margin(Margin(0, Sp(Theme::Spacing::XS), 0, 0)));
            }
            EndContainer();

            controls.Close = IconButton(KeyedID(S("toast_close"), entry.ID), Icons::Id::Close, ButtonOptions{}.Ghost().Size(controlSize));
            return controls;
        }
    } // namespace

    State* MakeState(SArena* arena, u32 capacity)
    {
        State* state = SArena_PushAndZeroStruct(arena, State);
        *state = {};
        state->Arena = arena;
        state->Capacity = max(1u, capacity);
        state->Slots = (State::Entry*)SArena_Alloc(arena, sizeof(State::Entry) * state->Capacity, alignof(State::Entry));
        state->Order = (u32*)SArena_Alloc(arena, sizeof(u32) * state->Capacity, alignof(u32));
        for (u32 i = 0; i < state->Capacity; ++i)
        {
            state->Slots[i] = {};
        }
        return state;
    }

    void ReleaseState(State* state) { (void)state; }

    Handle Show(State* state, const Params& params)
    {
        if (!state) return 0;
        if (state->Count == state->Capacity) RemoveAt(state, 0);

        u32 slot = 0;
        while (state->Slots[slot].ID != 0)
        {
            slot++;
        }

        State::Entry& entry = state->Slots[slot];
        entry.ID = state->NextHandle++;
        if (state->NextHandle == 0) state->NextHandle = 1;
        CopyInto(state->Arena, entry.Title, params.Title, c_titleLimit);
        CopyInto(state->Arena, entry.Message, params.Message, c_messageLimit);
        CopyInto(state->Arena, entry.Action, params.ActionLabel, c_actionLimit);
        entry.Kind = params.Kind;
        entry.DurationMs = params.DurationMs;
        entry.RemainingUs = (u64)params.DurationMs * 1000;
        entry.LastTickUs = 0;
        entry.CardID = 0;
        entry.Leaving = false;
        entry.Paused = false;
        Snap(&entry.Presence, 0.0f);

        state->Order[state->Count++] = slot;
        Runtime::RequestNextFrame(Runtime::FrameReason::Animation);
        return entry.ID;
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

    Result Build(const SChar* id, State* state, const Options& options)
    {
        const ComponentSize size = EffectiveComponentSize(options._Size);
        const Size32 window = GetWindowSize();
        const u16 inset = Sp(Theme::Spacing::XL);
        const u16 gap = Sp(Theme::Spacing::M);
        const bool bottom = options._Corner == Toast::Corner::BottomRight || options._Corner == Toast::Corner::BottomLeft;
        const bool right = options._Corner == Toast::Corner::BottomRight || options._Corner == Toast::Corner::TopRight;

        // Age, then retire, before anything is built: a toast that is done leaving is not drawn.
        Age(state, Runtime::GetFrameTimeUs());

        BeginFloatingLayer(Layer::Modal);

        Element& region = BeginContainer<Result>(id,
            ElementOptions{}
                .Width(SizeFill())
                .Height(SizeFill())
                .Position(Position::Absolute)
                .Padding(Padding(inset))
                .Vertical()
                .JustifyContent(bottom ? JustifyContent::End : JustifyContent::Start)
                .AlignItems(right ? AlignItems::End : AlignItems::Start));

        const u16 maxWidth = (u16)max(1, (i32)window.Width - 2 * (i32)inset);
        const ElementOptions cardOptions = ResolveCardOptions(options, size, maxWidth, bottom ? Margin(0, gap, 0, 0) : Margin(0, 0, 0, gap));

        Handle actionToast = 0;
        // Bottom stacks grow upward, so the newest sits nearest the corner either way.
        for (u32 n = 0; n < state->Count; ++n)
        {
            State::Entry& entry = state->Slots[state->Order[bottom ? n : state->Count - 1 - n]];
            const f32 presence = entry.Presence.Value;

            const Element* lastCard = entry.CardID.IsValid() ? GetElement(entry.CardID) : nullptr;
            const i32 cardHeight = lastCard ? lastCard->Geometry.BorderRect.Bottom - lastCard->Geometry.BorderRect.Top : 0;
            const i32 extent = cardHeight + gap;

            // The slot grows and shrinks with the toast so its neighbours glide rather than jump.
            ElementOptions slotOptions = ElementOptions{}.Width(SizeFit()).Vertical().AlignItems(right ? AlignItems::End : AlignItems::Start).FlexShrink(0);
            slotOptions.Layout.Height = presence >= 1.0f ? SizeFit() : SizePixels((u16)max(0, (i32)(presence * extent + 0.5f)));
            BeginContainer(KeyedID(S("__slot"), entry.ID), slotOptions);

            Element& card = BeginContainer<ItemResult>(KeyedID(S("toast"), entry.ID), cardOptions);
            card.DataAs<ItemResult>() = { entry.Title, entry.Message, entry.Action, entry.Kind, entry.ID, entry.DurationMs == 0 };
            if (presence < 1.0f)
            {
                card.Style.Opacity *= presence;
                // Rides the slot's growing edge: up from below for bottom stacks, down from above for top ones.
                card.VisualTransform.TranslateY = bottom ? 0 : -(i32)((1.0f - presence) * extent);
            }

            const CardControls controls = BuildCardContent(entry, size);

            ElementResult cardResult = EndContainer();
            EndContainer(); // slot

            entry.CardID = card.ID;
            entry.Paused = cardResult.MouseOver() || controls.Close.KeyboardFocus != KeyboardFocusState::None
                           || controls.Action.KeyboardFocus != KeyboardFocusState::None;

            if (entry.Leaving) continue;
            if (controls.Action.Activated())
            {
                actionToast = entry.ID;
                BeginLeaving(&entry);
            }
            else if (controls.Close.Activated())
            {
                BeginLeaving(&entry);
            }
        }

        region.DataAs<Result>().Count = Count(state);
        Result result = MakeResult<Result>(EndContainer());
        result.ActionToast = actionToast;
        EndFloatingLayer();
        return result;
    }
}