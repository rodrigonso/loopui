#include "loopui/pch.h"
#include "loopui/host/debug_overlay_internal.h"
#include "loopui/core/time.h"
#include "loopui/renderer/renderer_internal.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/input/actions.h"
#include "loopui/ui/ui.h"
#include "loopui/ui/ui_internal.h"

namespace Host::DebugOverlay
{
    struct SampleHistory
    {
        static constexpr u32 Capacity = 120;

        f32 Values[Capacity] = {};
        u32 NextIndex = 0;
        u32 Count = 0;
    };

    struct State
    {
        UI::Input::ActionHandle Toggle = {};
        bool Shown = false;
        SampleHistory FrameTimes = {};
        SampleHistory WorkTimes = {};
        SampleHistory GpuTimes = {};
        u64 LastFrameTick = 0;
    };

    static void RecordSample(SampleHistory& history, f32 value)
    {
        history.Values[history.NextIndex] = value;
        history.NextIndex = (history.NextIndex + 1) % SampleHistory::Capacity;
        if (history.Count < SampleHistory::Capacity) history.Count++;
    }

    static f32 Average(const SampleHistory& history)
    {
        if (history.Count == 0) return 0.0f;
        f32 sum = 0.0f;
        for (u32 i = 0; i < history.Count; i++) sum += history.Values[i];
        return sum / (f32)history.Count;
    }

    State* Create(SArena* arena)
    {
        State* state = SArena_Push<State>(arena);
        state->Toggle = UI::Input::RegisterAction(S("runtime.toggleDebugOverlay"),
            UI::Input::ActionOptions{}
                .Label(S("Toggle debug overlay"))
                .Description(S("Show or hide LoopUI runtime diagnostics"))
                .Default(::Input::PrimaryChord(::Input::Keys::Character(u'`'), ::Input::Modifier::Alt)));
        return state;
    }

    void Build(State* state)
    {
        if (UI::Input::Use(state->Toggle))
        {
            *state = { .Toggle = state->Toggle, .Shown = !state->Shown };
            Renderer::SetGpuTimingEnabled(state->Shown);
        }
        if (!state->Shown) return;

        SArena* frame = UI::GetArena();

        const f32 averageMs = Average(state->FrameTimes);
        const f32 fps = averageMs > 0.0f ? 1000.0f / averageMs : 0.0f;

        auto IdText = [frame](UI::ElementID id) -> const SChar*
        {
            if (!id.IsValid()) return S("(none)");
            if (const SChar* name = UI::GetElementIDText(id)) return name;

            constexpr u32 capacity = 24;
            SChar* text = SArena_PushArrayRaw<SChar>(frame, capacity);
            SStr_Format(text, capacity, S("0x%llX"), (unsigned long long)id.Value);
            return text;
        };

        auto KeyboardFocusStateName = [](UI::KeyboardFocusState focusState) -> const SChar*
        {
            switch (focusState)
            {
            case UI::KeyboardFocusState::Hot:
                return S("Hot");
            case UI::KeyboardFocusState::Active:
                return S("Active");
            default:
                return S("None");
            }
        };

        const UI::PhaseTimings phases = UI::GetPhaseTimings();

        SChar fpsLine[64], workLine[64], gpuLine[64], layoutLine[96], hotLine[128], activeLine[128], focusLine[128], poolLine[64];
        SStr_Format(fpsLine, S("FPS: %.0f  (%.1fms)"), fps, averageMs);
        SStr_Format(workLine, S("CPU: %.2fms"), Average(state->WorkTimes));
        SStr_Format(gpuLine, S("GPU: %.2fms"), Average(state->GpuTimes));
        SStr_Format(layoutLine, S("Measure %.2f  Arrange %.2f  Render %.2f  (ms)"), phases.MeasureMs, phases.ArrangeMs, phases.RenderMs);
        SStr_Format(hotLine, S("Hot: %s"), IdText(UI::GetHotID()));
        SStr_Format(activeLine, S("Active: %s"), IdText(UI::GetActiveID()));
        UI::KeyboardFocusInfo keyboardFocus = UI::GetKeyboardFocus();
        SStr_Format(focusLine, S("Keyboard: %s (%s)"), IdText(keyboardFocus.TargetID), KeyboardFocusStateName(keyboardFocus.State));
        SStr_Format(poolLine, S("Pool: %u / %u"), UI::GetElementPoolCount(), UI::GetElementPoolCapacity());

        Color overlayBg = Color(0, 0, 0, 180);
        Color textColor = Color(220, 220, 220, 255);

        UI::BeginFloatingLayer(UI::Layer::Debug);
        {
            UI::BeginContainer(S("__debug_overlay"), UI::ElementOptions{}
                                                         .Padding(UI::Padding(UI::Sp(8)))
                                                         .Width(UI::SizeFit())
                                                         .Height(UI::SizeFit())
                                                         .Gap(2)
                                                         .Position(UI::Position::Absolute)
                                                         .Inset(UI::Inset(8, 8, UI::InsetAuto, UI::InsetAuto))
                                                         .BackgroundColor(overlayBg));
            {
                UI::RequestNextFrame(UI::FrameReason::Animation);
                auto Line = [&](const SChar* id, const SChar* text, u16 fontSize = 11)
                {
                    const u32 length = (u32)SStr_Length(text);
                    UI::Text(id, SString_Make(frame, length + 1, text, length),
                        UI::TextOptions{}.FontColor(textColor).FontSize(fontSize));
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
            UI::EndContainer();
        }
        UI::EndFloatingLayer();
    }

    void RecordFrame(State* state, u64 frameStartTick)
    {
        if (!state->Shown) return;
        const u64 now = Time::GetHighResTicks();
        const f64 ticksToMs = 1000.0 / (f64)Time::GetHighResTickFrequency();
        if (state->LastFrameTick != 0) RecordSample(state->FrameTimes, (f32)((f64)(now - state->LastFrameTick) * ticksToMs));
        state->LastFrameTick = now;

        const Renderer::FrameTimings timings = Renderer::GetFrameTimings();
        const f32 workMs = (f32)((f64)(now - frameStartTick) * ticksToMs) - timings.WaitMs;
        RecordSample(state->WorkTimes, workMs > 0.0f ? workMs : 0.0f);
        if (timings.GpuMs > 0.0f) RecordSample(state->GpuTimes, timings.GpuMs);
    }
}
