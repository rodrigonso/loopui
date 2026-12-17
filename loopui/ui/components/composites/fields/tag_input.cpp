#include "loopui/pch.h"
#include "loopui/ui/components/composites/fields/tag_input.h"
#include "loopui/ui/components/controls/text_input.h"
#include "loopui/ui/components/controls/chip.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/internal/state_pool.h"

namespace UI::TagInput
{
    struct State
    {
        SArena* Arena = nullptr;
        SString* Tags = nullptr;
        u32* Keys = nullptr;
        u32 Count = 0;
        u32 MaxTags = 0;
        u32 MaxTagLength = 0;
        u32 NextKey = 0;
        u8 Growable : 1 = false;
        TextInput::State* Field = nullptr;

        struct BuildFrame
        {
            Element* Root = nullptr;
            const SChar* Delimiters = nullptr;
            const SChar* Placeholder = nullptr;
            ElementText FieldText = {};
            ElementBehaviorOptions Focus = {};
            u32 Next = 0;
            i32 RemoveIndex = -1;
            u16 FontSize = 0;
            u16 FieldInset = 0;
            ComponentSize Size = ComponentSize::Medium;
            ValidationState Status = ValidationState::None;
            u8 ItemOpen : 1 = false;
            u8 AllowDuplicates : 1 = false;
        };
        static_assert(sizeof(BuildFrame) <= 256);
        BuildFrame* Frame = nullptr;
    };

    namespace
    {
        constexpr u16 c_minFieldWidthDesign = 80;
        constexpr u16 c_minWidthDesign = 120;
        constexpr u16 c_maxChipWidthDesign = 240;
        constexpr u32 c_growableInitialCapacity = 16;

        bool IsDelimiter(SChar c, const SChar* delimiters)
        {
            if (!delimiters || !delimiters[0]) return c == u',';
            for (const SChar* d = delimiters; *d; ++d)
            {
                if (*d == c) return true;
            }
            return false;
        }

        void ReserveTags(State* state, u32 newCap)
        {
            const u32 oldCap = state->MaxTags;
            SString* newTags = SArena_PushArrayRaw<SString>(state->Arena, newCap);
            u32* newKeys = SArena_PushArray<u32>(state->Arena, newCap);
            for (u32 i = 0; i < oldCap; ++i)
            {
                newTags[i] = state->Tags[i];
                newKeys[i] = state->Keys[i];
            }
            for (u32 i = oldCap; i < newCap; ++i)
            {
                newTags[i] = SString_MakeEmpty(state->Arena, state->MaxTagLength + 1);
                newKeys[i] = 0;
            }
            state->Tags = newTags;
            state->Keys = newKeys;
            state->MaxTags = newCap;
        }

        enum class AddOutcome : u8
        {
            Added,
            Duplicate,
            Empty,
            Full,
        };

        AddOutcome TryAdd(State* state, const SChar* text, u32 length, bool allowDuplicates)
        {
            while (length > 0 && SChar_IsSpaceAscii(text[0]))
            {
                text++;
                length--;
            }
            while (length > 0 && SChar_IsSpaceAscii(text[length - 1])) length--;
            if (length == 0) return AddOutcome::Empty;

            if (length > state->MaxTagLength)
            {
                length = state->MaxTagLength;
                if (length > 0 && SChar_IsHighSurrogate(text[length - 1])) length--;
                if (length == 0) return AddOutcome::Empty;
            }

            if (!allowDuplicates)
            {
                for (u32 i = 0; i < state->Count; i++)
                {
                    if (SString_EqualsIgnoreCaseAscii(state->Tags[i], text, length)) return AddOutcome::Duplicate;
                }
            }
            if (state->Count >= state->MaxTags)
            {
                if (!state->Growable) return AddOutcome::Full;
                ReserveTags(state, state->MaxTags > 0 ? state->MaxTags * 2 : c_growableInitialCapacity);
            }

            SString slot = state->Tags[state->Count];
            SString_Clear(slot);
            SString_InsertRange(slot, 0, text, length);
            state->Keys[state->Count] = state->NextKey++;
            state->Count++;
            return AddOutcome::Added;
        }

        bool CommitText(State* state, bool submitted, bool allowDuplicates, const SChar* delimiters)
        {
            const SString text = TextInput::Text(state->Field);
            if (SString_IsEmpty(text)) return false;

            const u32 length = SString_Length(text);
            const SChar* typed = SString_Cstr(text);
            bool hasDelimiter = false;
            for (u32 i = 0; i < length && !hasDelimiter; i++) hasDelimiter = IsDelimiter(typed[i], delimiters);
            if (!submitted && !hasDelimiter) return false;

            SChar* chars = SArena_PushCopy<SChar>(GetArena(), typed, length);

            bool added = false;
            u32 rest = 0;
            for (u32 i = 0; i <= length; i++)
            {
                const bool end = i == length;
                if (!end && !IsDelimiter(chars[i], delimiters)) continue;
                if (end && !submitted) break;
                const AddOutcome outcome = TryAdd(state, chars + rest, i - rest, allowDuplicates);
                if (outcome == AddOutcome::Full) break;
                added |= outcome == AddOutcome::Added;
                rest = end ? length : i + 1;
            }

            TextInput::SetText(state->Field, chars + rest, length - rest);
            UI::RequestNextFrame(UI::FrameReason::Input);
            return added;
        }

        void RenderTagFrame(Element* element)
        {
            DefaultRenderForeground(element);
            if (!element->Behavior.SuppressKeyboardFocusRing)
            {
                UI::DrawFocusRing(element->Geometry.BorderRect, element->Style.BorderRadius, element->DataAs<Result>().FieldFocusT);
            }
        }

        TextInput::Options FieldOptions(const State::BuildFrame& frame, bool hasTags)
        {
            TextInput::Options field = TextInput::Options{}
                                           .Bare()
                                           .Placeholder(hasTags ? nullptr : frame.Placeholder)
                                           .ReadOnly(frame.Root->Behavior.Disabled)
                                           .Width(SizeFill())
                                           .MinWidth(SizePixels(Sp(c_minFieldWidthDesign)))
                                           .Height(SizeFit())
                                           .Padding(Padding(0, 0, 0, frame.FieldInset))
                                           .Border(Border(0))
                                           .FontSize(frame.FontSize);
            field.Behavior = frame.Focus;
            field.SuppressKeyboardFocusRing();
            field.Text = frame.FieldText.WithDefaults(field.Text);
            field.Text.FontSize = frame.FontSize;
            return field;
        }

        Chip::Options TagChipOptions(const State::BuildFrame& frame)
        {
            const bool disabled = frame.Root->Behavior.Disabled;
            Chip::Options chip = Chip::Options{}.Size(frame.Size).Removable(!disabled).MaxWidth(SizePixels(Sp(c_maxChipWidthDesign)));
            chip.Behavior.KeyboardFocusable = frame.Focus.KeyboardFocusable;
            chip.Behavior.SkipTabOrder = frame.Focus.SkipTabOrder;
            if (disabled) chip.Disabled().KeyboardFocusable(false).Opacity(1.0f);
            return chip;
        }
    }

    namespace
    {
        void DestroyState(State* state)
        {
            TextInput::ReleaseState(state->Field);
            SArena_Release(state->Arena);
        }

        UI::Internal::StatePool<State, DestroyState> g_statePool("UI::TagInput::State");
    }

    State* MakeState(u32 maxTags, u32 maxTagLength)
    {
        S_FAIL_IF(maxTagLength == 0, S("A tag input needs room for tags of at least one character"));
        const bool growable = maxTags == 0;
        const u32 initialCap = growable ? c_growableInitialCapacity : maxTags;
        State* state = g_statePool.Alloc();
        const size_t needed = (size_t)initialCap * (sizeof(SString) + sizeof(u32) + (size_t)(maxTagLength + 1) * sizeof(SChar)) + 4 * 1024;
        const size_t reserve = growable ? (16ull << 20) : (needed > 64 * 1024 ? needed : 64 * 1024);
        SArena* arena = SArena_Create({ .Name = "TagInput", .Reserve = reserve });
        state->Arena = arena;
        state->MaxTagLength = maxTagLength;
        state->Growable = growable;
        ReserveTags(state, initialCap);
        state->Field = TextInput::MakeState(maxTagLength + 1);
        return state;
    }

    void ReleaseState(State* state) { g_statePool.Free(state); }

    u32 Count(const State* state) { return state ? state->Count : 0; }

    u32 Capacity(const State* state) { return state ? state->MaxTags : 0; }

    SString Get(const State* state, u32 index)
    {
        S_FAIL_IF(!state || index >= state->Count, S("Tag index out of range"));
        return state->Tags[index];
    }

    bool Add(State* state, const SChar* text, u32 length, bool allowDuplicates)
    {
        if (!state || !text) return false;
        return TryAdd(state, text, length, allowDuplicates) == AddOutcome::Added;
    }

    void Remove(State* state, u32 index)
    {
        if (!state || index >= state->Count) return;
        const SString removed = state->Tags[index];
        for (u32 i = index; i + 1 < state->Count; i++)
        {
            state->Tags[i] = state->Tags[i + 1];
            state->Keys[i] = state->Keys[i + 1];
        }
        state->Count--;
        state->Tags[state->Count] = removed;
        SString_Clear(removed);
    }

    void Clear(State* state)
    {
        if (!state) return;
        for (u32 i = 0; i < state->Count; i++) SString_Clear(state->Tags[i]);
        state->Count = 0;
    }

    void SetText(State* state, const SChar* text, u32 length)
    {
        if (state) TextInput::SetText(state->Field, text, length);
    }

    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 3);
        Json::ObjectSet(arena, &value, S("count"), Json::MakeNumber(data.Count));
        Json::Value tags = Json::MakeArray(arena, data.Tags ? data.Count : 0);
        for (u32 i = 0; data.Tags && i < data.Count; i++) Json::ArrayPush(arena, &tags, CaptureString(arena, data.Tags[i]));
        Json::ObjectSet(arena, &value, S("tags"), tags);
        Json::ObjectSet(arena, &value, S("status"), Json::MakeString(arena, Chrome::ValidationName(data.Status)));
        return value;
    }

    Element& Begin(const SChar* id, State* state, const Options& options)
    {
        S_FAIL_IF(!state, S("TagInput::Begin needs a state from TagInput::MakeState"));
        S_FAIL_IF(state->Frame, S("TagInput: Begin without End"));
        const ComponentSize size = EffectiveComponentSize(options._Size);
        const ComponentMetrics metrics = GetComponentMetrics(size);
        const bool disabled = options.Behavior.Disabled.Or(false);
        const u16 fontSize = options.Text.FontSize.Or((u16)Theme::FontSize());

        const u16 lineHeight = Renderer::MeasureInlineLineHeight(options.Text.ToFontSpec(fontSize));
        const u16 tallest = max(Chip::Height(size), lineHeight);
        const f32 inner = ComputeControlHeightNoBorder(size);
        const u16 padV = inner > (f32)tallest ? (u16)((inner - (f32)tallest) / 2.0f) : (u16)0;
        const u16 gap = Sp(Theme::Spacing::XS);

        const u16 fieldInset = metrics.Insets.Left > padV ? (u16)(metrics.Insets.Left - padV) : (u16)0;

        ElementOptions defaults = Chrome::FieldFrame(size, options._Style, options._Status)
                                      .Width(SizeFill())
                                      .MinWidth(SizePixels(Sp(c_minWidthDesign)))
                                      .Height(SizeFit())
                                      .MinHeight(ControlMinHeight(size))
                                      .Row()
                                      .FlexWrap()
                                      .AlignItems(AlignItems::Center)
                                      .Gap(gap)
                                      .Padding(Padding(padV, metrics.Insets.Right, padV, padV));

        ElementOptions co = MergeElementOptions(options, defaults);
        co.Behavior.MouseClickable = co.Behavior.MouseClickable.Or(true);
        co.Behavior.Hoverable = co.Behavior.Hoverable.Or(true);
        co.Behavior.SuppressHoverOverlay = true;
        co.Behavior.SuppressPressedOverlay = true;
        co.Style.Cursor = options.Style.Cursor.Or(disabled ? Cursor::Arrow : Cursor::IBeam);
        co.Style.RenderForeground = RenderTagFrame;

        state->Frame = SArena_Push<State::BuildFrame>(GetArena());
        auto& frame = *state->Frame;
        frame.Focus = UI::Internal::TakeFocusOptions(co.Behavior);
        frame.Root = &BeginContainer<Result>(id, co);
        frame.Delimiters = CopyFrameText(options._Delimiters);
        frame.Placeholder = CopyFrameText(options._Placeholder);
        frame.FieldText = options.Text;
        frame.FontSize = fontSize;
        frame.FieldInset = fieldInset;
        frame.Size = size;
        frame.Status = options._Status;
        frame.AllowDuplicates = options._AllowDuplicates;
        return *frame.Root;
    }

    Element& BeginItem(State* state, u32 index)
    {
        S_FAIL_IF(!state || !state->Frame, S("TagInput: BeginItem outside Begin/End"));
        auto& frame = *state->Frame;
        S_FAIL_IF(frame.ItemOpen || GetCurrentParent() != frame.Root, S("TagInput: BeginItem inside another item"));
        S_FAIL_IF(index != frame.Next || index >= state->Count, S("TagInput: emit each tag once in order"));
        frame.ItemOpen = true;
        return Chip::Begin(KeyedID(S("tag"), state->Keys[index]), TagChipOptions(frame));
    }

    ItemResult EndItem(State* state)
    {
        S_FAIL_IF(!state || !state->Frame || !state->Frame->ItemOpen, S("TagInput: EndItem without BeginItem"));
        auto& frame = *state->Frame;
        const Chip::Result chip = Chip::End();
        S_FAIL_IF(GetCurrentParent() != frame.Root, S("TagInput: unbalanced scope inside a tag"));
        if (chip.Removed && frame.RemoveIndex < 0) frame.RemoveIndex = (i32)frame.Next;
        frame.ItemOpen = false;
        frame.Next++;
        return chip;
    }

    ItemResult BuildItem(State* state, u32 index)
    {
        auto& data = BeginItem(state, index).DataAs<Chip::Result>();
        data.Label = CopyFrameString(state->Tags[index]);
        const auto& text = GetInheritedStyle().Text;
        Text(S("__label"), data.Label, TextOptions{}.FontSize(*text.FontSize).FontColor(*text.FontColor).FlexShrink(1)
            .MinWidth(SizePixels(0)).TextOverflow(Renderer::TextOverflow::Ellipsis));
        return EndItem(state);
    }

    Result End(State* state)
    {
        S_FAIL_IF(!state || !state->Frame, S("TagInput: End without Begin"));
        const auto& frame = *state->Frame;
        S_FAIL_IF(frame.ItemOpen, S("TagInput: missing EndItem"));
        S_FAIL_IF(frame.Next != state->Count, S("TagInput: emit every tag before End"));
        S_FAIL_IF(GetCurrentParent() != frame.Root, S("TagInput: unbalanced scope inside the field"));
        state->Frame = nullptr;
        const bool disabled = frame.Root->Behavior.Disabled;

        Element& field = TextInput::Begin(S("__tag_input_field"), state->Field, FieldOptions(frame, state->Count > 0));
        const TextInput::Result fieldResult = TextInput::End(state->Field);
        UI::Internal::ApplyFocusedBorder(*frame.Root, field.State.IsKeyboardActive());
        const f32 fieldFocusT = field.State.SampleFocusT();

        const ElementResult base = EndContainer();

        bool removed = false;
        if (frame.RemoveIndex >= 0)
        {
            Remove(state, (u32)frame.RemoveIndex);
            removed = true;
            TextInput::RequestFocus(state->Field, false);
        }
        else if (!disabled && state->Count > 0 && fieldResult.BackspaceAtStart && SString_IsEmpty(TextInput::Text(state->Field)))
        {
            Remove(state, state->Count - 1);
            removed = true;
        }

        bool added = false;
        if (!disabled && (fieldResult.Changed || fieldResult.Submitted))
            added = CommitText(state, fieldResult.Submitted, frame.AllowDuplicates, frame.Delimiters);

        if (!disabled && base.Activated()) TextInput::RequestFocus(state->Field, false);
        if (removed || added) UI::RequestNextFrame(UI::FrameReason::Input);

        Result::Data* d = &frame.Root->DataAs<Result>();
        SString* tags = state->Count ? SArena_PushArrayRaw<SString>(GetArena(), state->Count) : nullptr;
        for (u32 i = 0; i < state->Count; i++) tags[i] = CopyFrameString(state->Tags[i]);
        d->Tags = tags;
        d->Count = state->Count;
        d->FieldFocusT = fieldFocusT;
        d->Status = frame.Status;

        Result result = MakeResult<Result>(base);
        result.Added = added;
        result.Removed = removed;
        result.Changed = added || removed;
        return result;
    }

    Result Build(const SChar* id, State* state, const Options& options)
    {
        Begin(id, state, options);
        for (u32 i = 0; i < state->Count; i++) BuildItem(state, i);
        return End(state);
    }
}
