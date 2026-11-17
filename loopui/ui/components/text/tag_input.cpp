#include "loopui/pch.h"
#include "loopui/ui/components/text/tag_input.h"
#include "loopui/ui/components/text/text_input.h"
#include "loopui/ui/components/chip.h"
#include "loopui/ui/components/container.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/chrome.h"
#include "loopui/runtime/runtime.h"

namespace UI::TagInput
{
    struct State
    {
        SString* Tags; // MaxTags fixed strings; the first Count are held, in order
        u32* Keys;     // one per held tag, so a chip keeps its element when an earlier tag goes
        u32 Count;
        u32 MaxTags;
        u32 MaxTagLength;
        u32 NextKey;
        TextInput::State* Field;
    };

    namespace
    {
        // The narrowest the typing area gets before it wraps under the chips.
        constexpr u16 c_minFieldWidthDesign = 80;
        constexpr u16 c_minWidthDesign = 120;
        // A longer tag's chip ends in an ellipsis.
        constexpr u16 c_maxChipWidthDesign = 240;

        bool EqualsIgnoringAsciiCase(SString held, const SChar* text, u32 length)
        {
            if (SString_Length(held) != length) return false;
            const SChar* chars = SString_Cstr(held);
            for (u32 i = 0; i < length; i++)
            {
                if (SChar_ToLowerAscii(chars[i]) != SChar_ToLowerAscii(text[i])) return false;
            }
            return true;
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
                if (length > 0 && SChar_IsHighSurrogate(text[length - 1])) length--; // never split a pair
                if (length == 0) return AddOutcome::Empty;
            }

            if (!allowDuplicates)
            {
                for (u32 i = 0; i < state->Count; i++)
                {
                    if (EqualsIgnoringAsciiCase(state->Tags[i], text, length)) return AddOutcome::Duplicate;
                }
            }
            if (state->Count >= state->MaxTags) return AddOutcome::Full;

            SString slot = state->Tags[state->Count];
            SString_Clear(slot);
            SString_InsertRange(slot, 0, text, length);
            state->Keys[state->Count] = state->NextKey++;
            state->Count++;
            return AddOutcome::Added;
        }

        // Backspace in the empty, focused field takes the last tag. Read off the queue before the
        // field builds, because the field would swallow it without reporting anything.
        u32 TakeBackspacesOnEmpty(State* state)
        {
            if (state->Count == 0 || !TextInput::IsFocused(state->Field) || !SString_IsEmpty(TextInput::GetText(state->Field))) return 0;

            u32 taken = 0;
            for (Event* evt = nullptr; NextEvent(&evt);)
            {
                if (evt->Kind != EventKind::Action || evt->Semantics.Kind != Input::Semantic::Edit) continue;
                if (evt->Semantics.Op != Input::EditOp::Delete || evt->Semantics.DeltaX >= 0) continue;
                if (evt->KeyPhase == ::Input::KeyPhase::Release) continue;
                ConsumeEvent(evt);
                taken++;
            }
            return taken;
        }

        // Commits the field's text: every comma-separated piece but the last on a comma, all of it
        // on Enter. What could not be held (the state is full) stays in the field.
        bool CommitText(State* state, bool submitted, bool allowDuplicates)
        {
            const SString text = TextInput::GetText(state->Field);
            if (SString_IsEmpty(text)) return false;

            const u32 length = SString_Length(text);
            const SChar* typed = SString_Cstr(text);
            bool hasComma = false;
            for (u32 i = 0; i < length && !hasComma; i++) hasComma = typed[i] == u',';
            if (!submitted && !hasComma) return false;

            // The field's buffer is about to be rewritten, so work from a copy.
            SChar* chars = (SChar*)SArena_Alloc(GetArena(), (size_t)length * sizeof(SChar), alignof(SChar));
            SStr_CopyRaw(chars, typed, length);

            bool added = false;
            u32 rest = 0;
            for (u32 i = 0; i <= length; i++)
            {
                const bool end = i == length;
                if (!end && chars[i] != u',') continue;
                if (end && !submitted) break;
                const AddOutcome outcome = TryAdd(state, chars + rest, i - rest, allowDuplicates);
                if (outcome == AddOutcome::Full) break;
                added |= outcome == AddOutcome::Added;
                rest = end ? length : i + 1;
            }

            TextInput::SetText(state->Field, chars + rest, length - rest);
            // The field drew the text before it was committed; draw the result.
            Runtime::RequestNextFrame(Runtime::FrameReason::Input);
            return added;
        }

        // The frame shows the field's keyboard focus, since the field itself is set flush inside it.
        void RenderTagFrame(Element* element)
        {
            DefaultRenderForeground(element);
            Chrome::DrawFocusRing(element->Geometry.BorderRect, element->Style.CornerRadius, element->DataAs<Result>().FieldFocusT);
        }

        // One chip per tag, keyed so a chip keeps its element when an earlier tag goes. Returns the
        // first tag whose chip asked to be removed, or -1.
        i32 BuildChips(const State* state, ComponentSize size, bool disabled)
        {
            // A disabled frame already fades everything in it; a chip must not fade twice.
            ChipOptions options = ChipOptions{}.Size(size).Removable(!disabled).MaxWidth(SizePixels(Theme::Sp(c_maxChipWidthDesign)));
            if (disabled) options.Disabled().KeyboardFocusable(false).Opacity(1.0f);

            i32 removeIndex = -1;
            for (u32 i = 0; i < state->Count; i++)
            {
                const ChipResult chip = Chip(KeyedID(S("tag"), state->Keys[i]), state->Tags[i], options);
                if (chip.Removed && removeIndex < 0) removeIndex = (i32)i;
            }
            return removeIndex;
        }

        // The field the text is typed into, set flush inside the frame after the chips.
        TextInput::Options FieldOptions(const Options& options, bool hasTags, u16 fontSize, u16 inset, bool disabled)
        {
            TextInput::Options field = TextInput::Options{}
                                           .Bare()
                                           .Placeholder(hasTags ? nullptr : options._Placeholder)
                                           .ReadOnly(disabled)
                                           .Width(SizeFill())
                                           .MinWidth(SizePixels(Theme::Sp(c_minFieldWidthDesign)))
                                           .Height(SizeFit())
                                           .Padding(Padding(inset, 0, 0, 0))
                                           .Border(Border(0))
                                           .FontSize(fontSize)
                                           .SuppressKeyboardFocusRing();
            field.Text.FontFamily = options.Text.FontFamily;
            field.Text.FontColor = options.Text.FontColor;
            field.Text.StyleFlags = options.Text.StyleFlags;
            return field;
        }
    } // namespace

    State* MakeState(SArena* arena, u32 maxTags, u32 maxTagLength)
    {
        S_FAIL_IF(maxTags == 0 || maxTagLength == 0, S("A tag input needs room for at least one tag of one character"));
        State* state = SArena_PushAndZeroStruct(arena, State);
        state->MaxTags = maxTags;
        state->MaxTagLength = maxTagLength;
        state->Tags = (SString*)SArena_Alloc(arena, sizeof(SString) * maxTags, alignof(SString));
        state->Keys = (u32*)SArena_Alloc(arena, sizeof(u32) * maxTags, alignof(u32));
        for (u32 i = 0; i < maxTags; i++)
        {
            state->Tags[i] = SString_MakeEmpty(arena, maxTagLength + 1);
            state->Keys[i] = 0;
        }
        state->Field = TextInput::MakeState(arena, maxTagLength + 1);
        return state;
    }

    void ReleaseState(State* state)
    {
        if (!state) return;
        TextInput::ReleaseState(state->Field);
    }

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
        // Rotate the removed slot's string to the end so every slot keeps its reservation.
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
        Json::Value value = Json::MakeObject(arena, 2);
        Json::ObjectSet(arena, &value, S("count"), Json::MakeNumber(data.Count));
        Json::Value tags = Json::MakeArray(arena, data.Tags ? data.Count : 0);
        for (u32 i = 0; data.Tags && i < data.Count; i++) Json::ArrayPush(arena, &tags, CaptureString(arena, data.Tags[i]));
        Json::ObjectSet(arena, &value, S("tags"), tags);
        return value;
    }

    Result Build(const SChar* id, State* state, const Options& options)
    {
        S_FAIL_IF(!state, S("TagInput::Build needs a state from TagInput::MakeState"));
        const ComponentSize size = EffectiveComponentSize(options._Size);
        const ComponentMetrics metrics = GetComponentMetrics(size);
        const bool disabled = options.Behavior.Disabled.Or(false);
        const u16 fontSize = options.Text.FontSize.Or((u16)Theme::FontSize());

        bool removed = false;
        if (!disabled)
        {
            for (u32 n = TakeBackspacesOnEmpty(state); n > 0 && state->Count > 0; n--)
            {
                Remove(state, state->Count - 1);
                removed = true;
            }
        }

        // Chips and the typed line centre in a box as tall as a field's, so with one line of tags
        // the frame is exactly a field's height and lines up with fields beside it.
        const u16 lineHeight = Renderer::MeasureInlineLineHeight(options.Text.FontFamily, fontSize);
        const u16 tallest = max(ChipHeight(size), lineHeight);
        const f32 inner = ComputeControlHeightNoBorder(size);
        const u16 padV = inner > (f32)tallest ? (u16)((inner - (f32)tallest) / 2.0f) : (u16)0;
        const u16 gap = Theme::Sp(Theme::Spacing::XS);

        // A chip sits as close to the frame's leading edge as to its top, and the typed text lines
        // up with an ordinary field's once there are no chips before it.
        const u16 fieldInset = metrics.Insets.Left > padV ? (u16)(metrics.Insets.Left - padV) : (u16)0;

        ElementOptions defaults = Chrome::FieldFrame(size, FieldStyle::Outlined)
                                      .Width(SizeFill())
                                      .MinWidth(SizePixels(Theme::Sp(c_minWidthDesign)))
                                      .Height(SizeFit())
                                      .MinHeight(ControlMinHeight(size))
                                      .Horizontal()
                                      .Wrap()
                                      .AlignItems(AlignItems::Center)
                                      .Gap(gap)
                                      .CrossGap(gap)
                                      .Padding(Padding(padV, padV, metrics.Insets.Right, padV));

        ElementOptions co = MergeElementOptions(static_cast<const ElementOptions&>(options), defaults);
        co.Behavior.MouseClickable = co.Behavior.MouseClickable.Or(true);
        co.Style.Cursor = options.Style.Cursor.Or(disabled ? Cursor::Arrow : Cursor::IBeam);
        co.Style.RenderForeground = RenderTagFrame;

        Element& frame = BeginContainer<Result>(id, co);
        const i32 removeIndex = BuildChips(state, size, disabled);
        Element& field = TextInput::BeginBuild(S("__tag_input_field"), state->Field, FieldOptions(options, state->Count > 0, fontSize, fieldInset, disabled));
        const TextInput::Result fieldResult = TextInput::EndBuild(state->Field);
        const f32 fieldFocusT = field.State.FocusT;

        const ElementResult base = EndContainer();

        if (removeIndex >= 0)
        {
            Remove(state, (u32)removeIndex);
            removed = true;
            TextInput::RequestFocus(state->Field, false);
        }

        bool added = false;
        if (!disabled && (fieldResult.Changed || fieldResult.Submitted)) added = CommitText(state, fieldResult.Submitted, options._AllowDuplicates);

        // A click on the frame around the chips types into the field.
        if (!disabled && base.Activated()) TextInput::RequestFocus(state->Field, false);
        if (removed || added) Runtime::RequestNextFrame(Runtime::FrameReason::Input);

        Result::Data* d = &frame.DataAs<Result>();
        SString* tags = state->Count ? (SString*)SArena_Alloc(GetArena(), sizeof(SString) * state->Count, alignof(SString)) : nullptr;
        for (u32 i = 0; i < state->Count; i++) tags[i] = CopyFrameString(state->Tags[i]);
        d->Tags = tags;
        d->Count = state->Count;
        d->FieldFocusT = fieldFocusT;

        Result result = MakeResult<Result>(base);
        result.Added = added;
        result.Removed = removed;
        result.Changed = added || removed;
        return result;
    }
}
