#include "loopui/ui/components/reorder_core.h"
#include <cmath>

namespace UI::ReorderCore
{
    namespace
    {
        struct Span
        {
            i64 First = -1;
            i64 Last = -1;
        };

        // The index of key, trying hint first: a drag finds the same items frame after frame.
        i64 Locate(const Model& model, u64 key, i64 hint)
        {
            if (key && model.Items && hint >= 0 && hint < model.Count && model.Items[hint].Key == key) return hint;
            return Find(model, key);
        }

        Span FindSpan(const Model& model, u64 firstKey, u64 lastKey, i64 firstHint = -1, i64 count = 1)
        {
            const i64 first = Locate(model, firstKey, firstHint);
            return { first, !lastKey || lastKey == firstKey ? first : Locate(model, lastKey, first < 0 ? -1 : first + count - 1) };
        }

        u64 Fingerprint(const Model& model, i64 first, i64 last)
        {
            u64 hash = 14695981039346656037ull;
            for (i64 i = first; i <= last; ++i) hash = (hash ^ model.Items[i].Key) * 1099511628211ull;
            return hash;
        }

        Span ResolveSource(const State& state, const Model& model)
        {
            const Span span = FindSpan(model, state.SourceKey, state.LastSourceKey, state.SourceIndex, state.SourceCount);
            return span.First >= 0 && span.Last >= span.First && span.Last - span.First + 1 == state.SourceCount && model.Items[span.First].Reorderable && Fingerprint(model, span.First, span.Last) == state.SourceFingerprint ? span : Span{};
        }

        bool DestinationValid(const State& state, const Model& model)
        {
            if (!state.Drop.AnchorKey) return true;
            const i64 anchor = Locate(model, state.Drop.AnchorKey, state.DropIndex);
            return anchor >= 0 && model.Items[anchor].DropTarget;
        }

        i64 Insertion(const Model& model, Span source, Destination destination, i64 anchorHint = -1)
        {
            const i64 anchor = Locate(model, destination.AnchorKey, anchorHint);
            if (source.First < 0 || source.Last < source.First || anchor < 0 || !model.Items[source.First].Reorderable || !model.Items[anchor].DropTarget || (anchor >= source.First && anchor <= source.Last)) return -1;
            const i64 insertion = anchor + (destination.After ? 1 : 0);
            return !destination.AllowUnchangedOrder && (insertion == source.First || insertion == source.Last + 1) ? -1 : insertion;
        }
    }

    i64 Find(const Model& model, u64 key)
    {
        if (!key || !model.Items) return -1;
        for (i64 i = 0; i < model.Count; ++i) if (model.Items[i].Key == key) return i;
        return -1;
    }

    Move Normalize(const Model& model, u64 sourceKey, u64 lastSourceKey, Destination destination)
    {
        const Span source = FindSpan(model, sourceKey, lastSourceKey);
        if (Insertion(model, source, destination) < 0) return {};
        return { sourceKey, model.Items[source.Last].Key, destination.AnchorKey, destination.After, true };
    }

    void Cancel(State* state) { if (state) *state = {}; }

    bool Sync(State* state, const Model& model, bool enabled)
    {
        if (!state) return false;
        const bool settle = state->Phase == Phase::Settling;
        if (settle || !enabled)
        {
            Cancel(state);
            return settle;
        }
        if (state->Active())
        {
            const Span source = ResolveSource(*state, model);
            if (source.First < 0 || !DestinationValid(*state, model)) Cancel(state);
            else state->SourceIndex = source.First;
        }
        return false;
    }

    bool Begin(State* state, const Model& model, u64 sourceKey, f32 pointer, u64 lastSourceKey)
    {
        if (!state) return false;
        Cancel(state);

        const auto [first, last] = FindSpan(model, sourceKey, lastSourceKey);
        if (first < 0 || last < first || !model.Items[first].Reorderable || !std::isfinite(pointer)) return false;

        state->Phase = Phase::Pressed;
        state->SourceKey = sourceKey;
        state->LastSourceKey = model.Items[last].Key;
        state->SourceCount = last - first + 1;
        state->SourceFingerprint = Fingerprint(model, first, last);
        state->SourceIndex = first;
        state->Origin = pointer;
        return true;
    }

    Result Update(State* state, const Model& model, const Input& input)
    {
        Result result = {};
        if (!state || !state->Active()) return result;
        result.Active = true;
        result.Released = input.Released;
        result.Dragging = state->Phase == Phase::Dragging;

        const Span source = ResolveSource(*state, model);
        if (!input.Enabled || input.Cancel || !std::isfinite(input.Pointer) || source.First < 0 || !DestinationValid(*state, model))
        {
            result.Cancelled = true;
            Cancel(state);
            return result;
        }
        state->SourceIndex = source.First;

        const f32 travel = input.Pointer - state->Origin;
        state->Offset = input.MinOffset > input.MaxOffset ? 0.0f : (travel < input.MinOffset ? input.MinOffset : (travel > input.MaxOffset ? input.MaxOffset : travel));
        if (input.ForceDrag || std::fabs(travel) > input.Threshold) state->Phase = Phase::Dragging;
        result.Dragging = state->Phase == Phase::Dragging;

        state->Drop = {};
        state->DropIndex = -1;
        if (result.Dragging && input.AllowDrop)
        {
            if (input.OverrideDestination) state->Drop = input.Drop;
            else
            {
                const auto [first, last] = source;
                const f32 start = model.Items[first].Start + state->Offset;
                const f32 end = model.Items[last].Start + model.Items[last].Extent + state->Offset;
                for (i64 i = last + 1; i < model.Count; ++i)
                {
                    const Item& item = model.Items[i];
                    if (end <= item.Start + item.Extent * 0.5f + input.Hysteresis) break;
                    if (!item.DropTarget) continue;
                    state->Drop = { item.Key, true };
                    state->DropIndex = i;
                }
                if (!state->Drop.AnchorKey)
                {
                    for (i64 i = first - 1; i >= 0; --i)
                    {
                        const Item& item = model.Items[i];
                        if (start >= item.Start + item.Extent * 0.5f - input.Hysteresis) break;
                        if (!item.DropTarget) continue;
                        state->Drop = { item.Key, false };
                        state->DropIndex = i;
                    }
                }
            }
        }

        if (input.Released)
        {
            if (result.Dragging && input.AllowDrop && Insertion(model, source, state->Drop, state->DropIndex) >= 0) result.Reorder = { state->SourceKey, state->LastSourceKey, state->Drop.AnchorKey, state->Drop.After, true };
            if (result.Reorder.Valid) state->Phase = Phase::Settling;
            else Cancel(state);
        }
        return result;
    }

    Arrangement Arrange(const State& state, const Model& model)
    {
        Arrangement arrangement = {};
        const Span source = state.Arranged() ? ResolveSource(state, model) : Span{};
        if (source.First < 0) return arrangement;
        arrangement.First = source.First;
        arrangement.Last = source.Last;
        arrangement.Offset = state.Offset;

        const Item* items = model.Items;
        const i64 insertion = Insertion(model, source, state.Drop, state.DropIndex);
        if (insertion > source.Last + 1)
        {
            arrangement.ShiftFirst = source.Last + 1;
            arrangement.ShiftLast = insertion;
            arrangement.Shift = items[source.First].Start - items[source.Last + 1].Start;
        }
        else if (insertion >= 0 && insertion < source.First)
        {
            arrangement.ShiftFirst = insertion;
            arrangement.ShiftLast = source.First;
            arrangement.Shift = items[source.Last].Start + items[source.Last].Extent - items[source.First - 1].Start - items[source.First - 1].Extent;
        }
        return arrangement;
    }

    f32 DisplacementAt(const Arrangement& arrangement, i64 index)
    {
        if (arrangement.First < 0 || index < 0) return 0;
        if (index >= arrangement.First && index <= arrangement.Last) return arrangement.Offset;
        return index >= arrangement.ShiftFirst && index < arrangement.ShiftLast ? arrangement.Shift : 0;
    }

    void Displacements(const State& state, const Model& model, f32* offsets)
    {
        if (!offsets) return;
        const Arrangement arrangement = Arrange(state, model);
        for (i64 i = 0; i < model.Count; ++i) offsets[i] = DisplacementAt(arrangement, i);
    }
}
