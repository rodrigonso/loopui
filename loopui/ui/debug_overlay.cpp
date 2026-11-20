#include "loopui/pch.h"
#include "loopui/ui/debug_overlay.h"
#include "loopui/core/time.h"
#include "loopui/platform/renderer/renderer.h"
#include "loopui/runtime/runtime.h"
#include "loopui/ui/components/container.h"
#include "loopui/ui/components/text/text.h"
#include "loopui/ui/input/actions.h"
#include "loopui/ui/ui.h"

namespace UI::Internal::DebugOverlay
{
    namespace
    {
        struct SampleHistory
        {
            static constexpr u32 Capacity = 120;

            f32 Values[Capacity] = {};
            u32 NextIndex = 0;
            u32 Count = 0;
        };
    }

    struct State
    {
        Input::ActionHandle Toggle = {};
        bool Shown = false;
        SampleHistory FrameTimes = {};
        SampleHistory WorkTimes = {};
        SampleHistory GpuTimes = {};
        u64 LastFrameTick = 0;
    };

    namespace
    {
        State* g_state = nullptr;

        void RecordSample(SampleHistory& history, f32 value)
        {
            history.Values[history.NextIndex] = value;
            history.NextIndex = (history.NextIndex + 1) % SampleHistory::Capacity;
            if (history.Count < SampleHistory::Capacity) history.Count++;
        }

        f32 Average(const SampleHistory& history)
        {
            if (history.Count == 0) return 0.0f;
            f32 sum = 0.0f;
            for (u32 i = 0; i < history.Count; i++) sum += history.Values[i];
            return sum / (f32)history.Count;
        }
    }

    State* Create(SArena* permanentArena)
    {
        State* state = SArena_PushAndZeroStruct(permanentArena, State);
        *state = {};
        state->Toggle = Input::RegisterAction(S("runtime.toggleDebugOverlay"),
            Input::ActionOptions{}
                .Label(S("Toggle debug overlay"))
                .Description(S("Show or hide LoopUI runtime diagnostics"))
                .Default(::Input::PrimaryChord(::Input::Keys::Character(u'`'))));
        return state;
    }

    void Bind(State* state) { g_state = state; }

    void Build()
    {
        if (Input::Use(g_state->Toggle))
        {
            g_state->Shown = !g_state->Shown;
            // Samples are only taken while shown, so none span the frames it was hidden.
            g_state->FrameTimes = {};
            g_state->WorkTimes = {};
            g_state->GpuTimes = {};
            g_state->LastFrameTick = 0;
        }
        if (!g_state->Shown) return;
        // Its numbers change every frame.
        Runtime::RequestNextFrame(Runtime::FrameReason::Animation);

            SArena* frame = GetArena();

            const f32 averageMs = Average(g_state->FrameTimes);
            const f32 fps = averageMs > 0.0f ? 1000.0f / averageMs : 0.0f;

            auto IdText = [frame](ElementID id) -> const SChar*
            {
                if (id == 0) return S("(none)");
                if (id.Text) return id.Text;

                constexpr u32 capacity = 24;
                SChar* text = (SChar*)SArena_Alloc(frame, capacity * sizeof(SChar), alignof(SChar));
                SStr_Format(text, capacity, S("0x%llX"), (unsigned long long)id.Value);
                return text;
            };

            auto KeyboardFocusStateName = [](KeyboardFocusState state) -> const SChar*
            {
                switch (state)
                {
                case KeyboardFocusState::Hot:
                    return S("Hot");
                case KeyboardFocusState::Active:
                    return S("Active");
                default:
                    return S("None");
                }
            };

            const PhaseTimings phases = GetPhaseTimings();

            SChar fpsLine[64], workLine[64], gpuLine[64], layoutLine[96], hotLine[128], activeLine[128], focusLine[128], poolLine[64];
            SStr_Format(fpsLine, S("FPS: %.0f  (%.1fms)"), fps, averageMs);
            SStr_Format(workLine, S("CPU: %.2fms"), Average(g_state->WorkTimes));
            SStr_Format(gpuLine, S("GPU: %.2fms"), Average(g_state->GpuTimes));
            SStr_Format(layoutLine, S("Measure %.2f  Arrange %.2f  Render %.2f  (ms)"), phases.MeasureMs, phases.ArrangeMs, phases.RenderMs);
            SStr_Format(hotLine, S("Hot: %s"), IdText(GetHotID()));
            SStr_Format(activeLine, S("Active: %s"), IdText(GetActiveID()));
            KeyboardFocusInfo keyboardFocus = GetKeyboardFocus();
            SStr_Format(focusLine, S("Keyboard: %s (%s)"), IdText(keyboardFocus.TargetID), KeyboardFocusStateName(keyboardFocus.State));
            SStr_Format(poolLine, S("Pool: %u / %u"), GetElementPoolCount(), GetElementPoolCapacity());

            Color overlayBg = Color(0, 0, 0, 180);
            Color textColor = Color(220, 220, 220, 255);

            BeginFloatingLayer(Layer::Debug);
            {
                BeginContainer(S("__debug_overlay"), ElementOptions{}
                                                             .Padding(Padding(Sp(8)))
                                                             .Width(SizeFit())
                                                             .Height(SizeFit())
                                                             .Gap(2)
                                                             .Position(Position::Absolute)
                                                             .Inset(Inset(8, 8, InsetAuto, InsetAuto))
                                                             .BackgroundColor(overlayBg));
                {
                    auto Line = [&](const SChar* id, const SChar* text, u16 fontSize = 11)
                    {
                        const u32 length = (u32)SStr_Length(text);
                        Text(id, SString_Make(frame, length + 1, text, length), TextOptions{}.FontColor(textColor).FontSize(fontSize));
                    };
                    Line(S("fps"), fpsLine, 14);
                    Line(S("work"), workLine);
                    Line(S("gpu"), gpuLine);
                    Line(S("layout"), layoutLine);
                    Line(S("hot"), hotLine);
                    Line(S("active"), activeLine);
                    Line(S("focus"), focusLine);
                    Line(S("pool"), poolLine);
                }
                EndContainer();
            }
            EndFloatingLayer();
    }

    void RecordFrame(u64 frameStartTick)
    {
        if (!g_state->Shown) return;
        const u64 now = Time::GetHighResTicks();
        const f64 ticksToMs = 1000.0 / (f64)Time::GetHighResTickFrequency();
        if (g_state->LastFrameTick != 0) RecordSample(g_state->FrameTimes, (f32)((f64)(now - g_state->LastFrameTick) * ticksToMs));
        g_state->LastFrameTick = now;

        const Renderer::FrameTimings timings = Renderer::GetFrameTimings();
        const f32 workMs = (f32)((f64)(now - frameStartTick) * ticksToMs) - timings.WaitMs;
        RecordSample(g_state->WorkTimes, workMs > 0.0f ? workMs : 0.0f);
        if (timings.GpuMs > 0.0f) RecordSample(g_state->GpuTimes, timings.GpuMs);
    }
}
