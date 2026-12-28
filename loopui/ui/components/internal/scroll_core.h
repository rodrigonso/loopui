#pragma once
#include "loopui/core/types/basictypes.h"

namespace UI::ScrollCore
{
    struct Pt
    {
        i64 Idx = 0;
        f32 Off = 0.0f;
    };

    using RowExtentResolver = f32 (*)(i64 rowIndex, void* context);
    using RowStartResolver = f32 (*)(i64 rowIndex, void* context);
    using RowAtPixelResolver = i64 (*)(f32 pixel, void* context);

    struct Metrics
    {
        i64 RowCount = 0;
        f32 ViewportExtent = 0.0f;
        f32 Stride = 0.0f;
        f32 LastRowTrim = 0.0f;
        RowExtentResolver RowExtent = nullptr;
        RowStartResolver RowStart = nullptr;
        RowAtPixelResolver RowAtPixel = nullptr;
        void* Context = nullptr;
    };

    struct State
    {
        Pt Target = {};
        f32 Debt = 0.0f;
    };

    inline void Rescale(State* state, f32 ratio)
    {
        state->Target.Off *= ratio;
        state->Debt *= ratio;
    }

    f32 RowExtentAt(const Metrics& metrics, i64 rowIndex);
    Pt Normalize(const Metrics& metrics, Pt pt);
    Pt MaxPt(const Metrics& metrics);
    Pt Clamp(const Metrics& metrics, Pt pt);
    Pt AlignToRow(const Metrics& metrics, Pt pt);
    i32 Compare(Pt a, Pt b);
    f32 Distance(const Metrics& metrics, Pt from, Pt to);

    f32 ToPixels(const Metrics& metrics, Pt pt);
    Pt FromPixels(const Metrics& metrics, f32 pixels);

    Pt Displayed(const Metrics& metrics, const State& state);
    f32 ApplyDelta(const Metrics& metrics, State* state, f32 deltaPixels, bool animate, bool rowSnap = false);
    void SnapTo(const Metrics& metrics, State* state, Pt pt);
    void SnapToPixels(const Metrics& metrics, State* state, f32 pixels);
    void Advance(State* state);
    bool ClampState(const Metrics& metrics, State* state);

    struct LinearState
    {
        f32 Target = 0.0f;
        f32 Debt = 0.0f;
    };

    inline void Rescale(LinearState* state, f32 ratio)
    {
        state->Target *= ratio;
        state->Debt *= ratio;
    }

    f32 Displayed(const LinearState& state);
    f32 ApplyDelta(LinearState* state, f32 delta, f32 minValue, f32 maxValue, bool animate);
    void SnapTo(LinearState* state, f32 value);
    void Advance(LinearState* state);
    bool ClampState(LinearState* state, f32 minValue, f32 maxValue);
}
