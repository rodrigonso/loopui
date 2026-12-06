#include "loopui/pch.h"
#include "loopui/ui/components/internal/scroll_core.h"

namespace UI::ScrollCore
{
    namespace
    {
        constexpr f32 c_debtSnapThreshold = 0.5f;

        bool AdvanceDebt(f32* debt, f32 rate)
        {
            if (*debt == 0.0f) return false;

            *debt -= *debt * max(0.0f, min(rate, 1.0f));
            if (fabsf(*debt) < c_debtSnapThreshold)
            {
                *debt = 0.0f;
                return false;
            }
            return true;
        }
    }

    f32 RowExtentAt(const Metrics& metrics, i64 rowIndex)
    {
        if (metrics.Stride > 0.0f) return metrics.Stride;
        if (!metrics.RowExtent || rowIndex < 0 || rowIndex >= metrics.RowCount) return 0.0f;
        return max(0.0f, metrics.RowExtent(rowIndex, metrics.Context));
    }

    Pt Normalize(const Metrics& metrics, Pt pt)
    {
        if (metrics.RowCount <= 0) return {};
        const i64 last = metrics.RowCount - 1;

        if (metrics.Stride > 0.0f)
        {
            const f32 rows = floorf(pt.Off / metrics.Stride);
            const i64 idx = pt.Idx + (i64)rows;
            if (idx < 0) return { 0, -1.0f };
            if (idx > last) return { last, metrics.Stride };
            return { idx, pt.Off - rows * metrics.Stride };
        }

        if (pt.Idx < 0) return { 0, -1.0f };
        if (pt.Idx > last) return { last, RowExtentAt(metrics, last) };

        i64 idx = pt.Idx;
        f32 off = pt.Off;
        while (off < 0.0f)
        {
            if (idx == 0) return { 0, off };
            idx--;
            off += RowExtentAt(metrics, idx);
        }
        for (;;)
        {
            const f32 extent = RowExtentAt(metrics, idx);
            if (off < extent || idx == last) break;
            off -= extent;
            idx++;
        }
        return { idx, off };
    }

    Pt MaxPt(const Metrics& metrics)
    {
        if (metrics.RowCount <= 0) return {};
        const i64 last = metrics.RowCount - 1;
        if (metrics.ViewportExtent <= 0.0f) return { last, 0.0f };

        const f32 view = metrics.ViewportExtent + metrics.LastRowTrim;

        if (metrics.Stride > 0.0f)
        {
            const i64 whole = (i64)(view / metrics.Stride);
            const f32 rest = view - (f32)whole * metrics.Stride;
            i64 idx = metrics.RowCount - whole;
            f32 off = 0.0f;
            if (rest > 0.0f)
            {
                idx--;
                off = metrics.Stride - rest;
            }
            if (idx < 0) return {};
            return { idx, off };
        }

        i64 idx = last;
        f32 remaining = view;
        for (;;)
        {
            const f32 extent = RowExtentAt(metrics, idx);
            if (remaining <= extent) return { idx, extent - remaining };
            remaining -= extent;
            if (idx == 0) return {};
            idx--;
        }
    }

    Pt Clamp(const Metrics& metrics, Pt pt)
    {
        if (metrics.RowCount <= 0) return {};
        pt = Normalize(metrics, pt);
        if (pt.Idx < 0 || (pt.Idx == 0 && pt.Off < 0.0f)) return {};

        const Pt limit = MaxPt(metrics);
        return Compare(pt, limit) > 0 ? limit : pt;
    }

    Pt AlignToRow(const Metrics& metrics, Pt pt)
    {
        if (metrics.RowCount <= 0) return {};

        pt = Normalize(metrics, pt);
        if (pt.Idx < 0 || (pt.Idx == 0 && pt.Off < 0.0f)) return {};

        const f32 extent = RowExtentAt(metrics, pt.Idx);
        const bool nearer = extent > 0.0f && pt.Off * 2.0f >= extent;
        return Clamp(metrics, { nearer ? pt.Idx + 1 : pt.Idx, 0.0f });
    }

    i32 Compare(Pt a, Pt b)
    {
        if (a.Idx != b.Idx) return a.Idx < b.Idx ? -1 : 1;
        if (a.Off != b.Off) return a.Off < b.Off ? -1 : 1;
        return 0;
    }

    f32 Distance(const Metrics& metrics, Pt from, Pt to)
    {
        if (from.Idx == to.Idx) return to.Off - from.Off;
        if (from.Idx > to.Idx) return -Distance(metrics, to, from);
        if (metrics.Stride > 0.0f) return (f32)(to.Idx - from.Idx) * metrics.Stride + to.Off - from.Off;
        if (metrics.RowStart) return metrics.RowStart(to.Idx, metrics.Context) - metrics.RowStart(from.Idx, metrics.Context) + to.Off - from.Off;

        f32 distance = -from.Off;
        for (i64 row = from.Idx; row < to.Idx; row++) distance += RowExtentAt(metrics, row);
        return distance + to.Off;
    }

    f32 ToPixels(const Metrics& metrics, Pt pt)
    {
        if (metrics.Stride > 0.0f) return (f32)pt.Idx * metrics.Stride + pt.Off;
        if (metrics.RowStart) return metrics.RowStart(pt.Idx, metrics.Context) + pt.Off;

        f32 pixels = pt.Off;
        for (i64 row = 0; row < pt.Idx && row < metrics.RowCount; row++) pixels += RowExtentAt(metrics, row);
        return pixels;
    }

    Pt FromPixels(const Metrics& metrics, f32 pixels)
    {
        if (metrics.RowCount <= 0) return {};
        const f32 clamped = max(0.0f, pixels);

        if (metrics.Stride > 0.0f)
        {
            const i64 idx = min((i64)(clamped / metrics.Stride), metrics.RowCount - 1);
            return Clamp(metrics, { idx, clamped - (f32)idx * metrics.Stride });
        }
        if (metrics.RowAtPixel && metrics.RowStart)
        {
            const i64 idx = max(0LL, min(metrics.RowAtPixel(clamped, metrics.Context), metrics.RowCount - 1));
            return Clamp(metrics, { idx, clamped - metrics.RowStart(idx, metrics.Context) });
        }

        f32 consumed = 0.0f;
        for (i64 row = 0; row < metrics.RowCount - 1; row++)
        {
            const f32 extent = RowExtentAt(metrics, row);
            if (consumed + extent > clamped) return Clamp(metrics, { row, clamped - consumed });
            consumed += extent;
        }
        return Clamp(metrics, { metrics.RowCount - 1, clamped - consumed });
    }

    Pt Displayed(const Metrics& metrics, const State& state) { return Clamp(metrics, { state.Target.Idx, state.Target.Off - state.Debt }); }

    f32 ApplyDelta(const Metrics& metrics, State* state, f32 deltaPixels, bool animate)
    {
        if (!state || deltaPixels == 0.0f) return 0.0f;

        const Pt base = animate ? state->Target : Displayed(metrics, *state);
        const Pt moved = Clamp(metrics, { base.Idx, base.Off + deltaPixels });
        const f32 applied = Distance(metrics, base, moved);

        state->Target = moved;
        if (animate) state->Debt += applied;
        else state->Debt = 0.0f;
        return applied;
    }

    f32 ApplyDeltaByRows(const Metrics& metrics, State* state, f32 deltaPixels, bool animate)
    {
        if (!state || deltaPixels == 0.0f) return 0.0f;

        const Pt base = animate ? state->Target : Displayed(metrics, *state);
        const Pt anchor = AlignToRow(metrics, base);
        const f32 extent = RowExtentAt(metrics, anchor.Idx);
        if (extent <= 0.0f) return ApplyDelta(metrics, state, deltaPixels, animate);

        i64 rows = (i64)roundf(deltaPixels / extent);
        if (rows == 0) rows = deltaPixels > 0.0f ? 1 : -1;

        const Pt moved = Clamp(metrics, { anchor.Idx + rows, 0.0f });
        const f32 applied = Distance(metrics, base, moved);

        state->Target = moved;
        if (animate) state->Debt += applied;
        else state->Debt = 0.0f;
        return applied;
    }

    f32 ApplyWheel(const Metrics& metrics, State* state, f32 deltaPixels, bool precise, bool rowSnap)
    {
        if (rowSnap && !precise) return ApplyDeltaByRows(metrics, state, deltaPixels, true);
        return ApplyDelta(metrics, state, deltaPixels, !precise);
    }

    void SnapTo(const Metrics& metrics, State* state, Pt pt)
    {
        if (!state) return;
        state->Target = Clamp(metrics, pt);
        state->Debt = 0.0f;
    }

    void SnapToPixels(const Metrics& metrics, State* state, f32 pixels) { SnapTo(metrics, state, FromPixels(metrics, pixels)); }

    bool Advance(State* state, f32 rate) { return state && AdvanceDebt(&state->Debt, rate); }

    bool ClampState(const Metrics& metrics, State* state)
    {
        if (!state) return false;

        const Pt displayed = Displayed(metrics, *state);
        const Pt target = Clamp(metrics, state->Target);
        const f32 debt = Distance(metrics, displayed, target);
        const f32 clampedDebt = fabsf(debt) < c_debtSnapThreshold ? 0.0f : debt;
        const bool changed = Compare(target, state->Target) != 0 || clampedDebt != state->Debt;
        state->Target = target;
        state->Debt = clampedDebt;
        return changed;
    }

    f32 Displayed(const LinearState& state) { return state.Target - state.Debt; }

    f32 ApplyDelta(LinearState* state, f32 delta, f32 minValue, f32 maxValue, bool animate)
    {
        if (!state || delta == 0.0f) return 0.0f;

        const f32 base = animate ? state->Target : Displayed(*state);
        const f32 moved = max(minValue, min(base + delta, maxValue));
        const f32 applied = moved - base;

        state->Target = moved;
        if (animate) state->Debt += applied;
        else state->Debt = 0.0f;
        return applied;
    }

    void SnapTo(LinearState* state, f32 value)
    {
        if (!state) return;
        state->Target = value;
        state->Debt = 0.0f;
    }

    bool Advance(LinearState* state, f32 rate) { return state && AdvanceDebt(&state->Debt, rate); }

    bool ClampState(LinearState* state, f32 minValue, f32 maxValue)
    {
        if (!state) return false;

        const f32 current = Displayed(*state);
        const f32 target = max(minValue, min(state->Target, maxValue));
        const f32 displayed = max(minValue, min(current, maxValue));
        if (target == state->Target && displayed == current) return false;

        state->Target = target;
        state->Debt = target - displayed;
        return true;
    }
}
