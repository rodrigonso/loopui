#include "tests/unit/support.h"
#include "loopui/renderer/internal/draw_list.h"
#include "loopui/renderer/path_internal.h"
#include "loopui/renderer/renderer_internal.h"
#include "loopui/renderer/shader.h"
#include "loopui/platform/windowing/windowing_internal.h"
#include "loopui/runtime/event_queue_internal.h"
#include <math.h>

namespace UnitTests
{
    void DrawBuffer_Resize_PreservesHeadroomAndAvoidsOverflow()
    {
        using Renderer::DrawBufferCapacity;
        Expect(!DrawBufferCapacity(0, 0, 128, false, 0) && !DrawBufferCapacity(0, 0, 128, true, 512),
            "an idle frame slot stays unallocated even when another slot saw a peak");
        const u32 grown = DrawBufferCapacity(0, 513, 128, false, 0);
        Expect(grown >= 513 && DrawBufferCapacity(grown, 20, 128, false, 20) == grown, "draw buffers keep spare capacity until shrink");
        Expect(DrawBufferCapacity(grown, 20, 128, true, 20) == 128, "shrink keeps the initial draw buffer allocation");
        Expect(DrawBufferCapacity(900, 20, 128, true, 300) == 900 && DrawBufferCapacity(901, 20, 128, true, 300) == 600,
            "shrink requires more than triple the demand and leaves headroom");
        Expect(DrawBufferCapacity(12796, 3241, 2048, true, 6663) == 12796, "a light graph keeps capacity for the recent peak");
        Expect(DrawBufferCapacity(4096, 6663, 2048, true, 20) >= 6663, "the current frame can grow beyond a quiet window");
        Expect(DrawBufferCapacity(UINT32_MAX, UINT32_MAX / 2, 128, true, 20) == UINT32_MAX,
            "large draw counts do not wrap the shrink threshold");
    }

    void Window_ResizeWait_RejectsStaleFramesAndWakesOnShutdown()
    {
        using Windowing::Internal::ResizeSync;
        Windowing::Internal::WindowState window;
        const Size32 size = { 640, 480 };
        window.Metrics.ClientSize = size;
        window.Metrics.Token.Resize = 3;
        Expect(!window.BeginResizeWaitLocked(), "startup does not block on an inactive renderer");
        window.SetRenderThreadActive(true);
        Expect(window.BeginResizeWaitLocked(), "wait for the newly published size");
        window.MarkResizePresented(2);
        Expect(window.CheckResizeLocked({ 1 }, size) == ResizeSync::Stale, "an earlier frame can have the same pixel size");
        Expect(window.CheckResizeLocked({ 3 }, { 320, 240 }) == ResizeSync::Stale, "a mismatched surface cannot complete the resize");
        Expect(window.CheckResizeLocked({ 3 }, size) == ResizeSync::Matching, "the requested frame can be handed off");
        window.MarkResizePresented(3);
        Expect(SEventWaitFor(&window.ResizeReady, 0), "submission wakes the window thread");
        window.MarkResizePresented(1);
        Expect(!window.BeginResizeWaitLocked(), "late submission cannot roll back the presented generation");

        ++window.Metrics.Token.Resize;
        Expect(window.BeginResizeWaitLocked(), "the next resize waits independently");
        window.SetRenderThreadActive(false);
        Expect(SEventWaitFor(&window.ResizeReady, 0) && window.CheckResizeLocked({ 4 }, size) == ResizeSync::None,
            "shutdown wakes the waiter and closes the surface handoff");
    }

    void Window_BackdropFallback_PreservesRequestAndRestoresMaterial()
    {
        using Windowing::Backdrop;
        Windowing::Internal::WindowState window;
        const auto& backdrop = window.Metrics.Backdrop;
        Backdrop native = Backdrop::Solid;
        u32 calls = 0;
        auto apply = [&](Backdrop mode)
        {
            ++calls;
            if (mode == Backdrop::Frosted) return false;
            native = mode;
            return true;
        };
        auto present = [&] { window.CompleteBackdrop(window.Metrics.Token.Backdrop, apply); };

        window.UpdateBackdrop(Backdrop::Subtle, true, apply);
        const u32 activation = window.Metrics.Token.Backdrop;
        Expect(native == Backdrop::Subtle && backdrop.ForFrame() == Backdrop::Solid, "keep painting solid while activating");
        Expect(backdrop.PresetForFrame() == Backdrop::Solid, "a reveal never flashes the custom fallback color");
        window.UpdateBackdrop(Backdrop::Subtle, true, apply);
        window.CompleteBackdrop(activation, apply);
        Expect(calls == 1 && backdrop.ForFrame() == native, "unchanged preferences do not restart activation");

        window.UpdateBackdrop(Backdrop::Subtle, true, apply, true);
        Expect(calls == 2, "composition restart reapplies an unchanged material");
        present();
        window.UpdateBackdrop(Backdrop::Subtle, false, apply);
        Expect(native == Backdrop::Subtle && backdrop.ForFrame() == Backdrop::Solid, "policy fallback waits for an opaque frame");
        Expect(backdrop.PresetForFrame() == Backdrop::Subtle, "the first opaque frame uses the disabled material's fallback");
        present();
        Expect(native == Backdrop::Solid && backdrop.Requested == Backdrop::Subtle, "fallback retains the request");

        window.UpdateBackdrop(backdrop.Requested, true, apply);
        present();
        Expect(native == Backdrop::Subtle && backdrop.ForFrame() == native, "restoring transparency reapplies the request");
        window.UpdateBackdrop(Backdrop::Frosted, true, apply);
        Expect(native == Backdrop::Subtle && backdrop.ForFrame() == Backdrop::Solid, "failed switch keeps the old material covered");
        Expect(backdrop.PresetForFrame() == Backdrop::Frosted, "a failed switch uses the new material's fallback");
        present();
        Expect(native == Backdrop::Solid && backdrop.Requested == Backdrop::Frosted, "a failed switch clears the previous material");
    }

    void Window_BackdropReversal_IgnoresStalePresentations()
    {
        using Windowing::Backdrop;
        Windowing::Internal::WindowState window;
        const auto& frame = window.Metrics;
        Backdrop native = Backdrop::Solid;
        auto apply = [&](Backdrop mode) { native = mode; return true; };

        window.UpdateBackdrop(Backdrop::Subtle, true, apply);
        const u32 first = frame.Token.Backdrop;
        window.RequestBackdrop(Backdrop::Solid, apply);
        const u32 removal = frame.Token.Backdrop;
        window.CompleteBackdrop(first, apply);
        Expect(native == Backdrop::Subtle && frame.Token.Backdrop == removal, "an older frame cannot remove the material");

        window.UpdateBackdrop(Backdrop::Layered, true, apply);
        const auto replacement = frame.Token;
        window.CompleteBackdrop(removal, apply);
        Expect(native == Backdrop::Layered && frame.Backdrop.ForFrame() == Backdrop::Solid, "stale removal cannot reveal a new material");
        Expect(replacement.Resize == 0, "backdrop changes do not advance resize synchronization");
        ++window.Metrics.Token.Resize;
        window.CompleteBackdrop(replacement.Backdrop, apply);
        Expect(frame.Backdrop.ForFrame() == Backdrop::Layered, "resize does not invalidate the matching presentation");
    }

    void Window_BackdropRemovalFailure_RetriesWithoutSpinning()
    {
        using Windowing::Backdrop;
        Windowing::Internal::WindowState window;
        u32 wakes = 0;
        auto* queue = EventQueue::Create(g_arena, [](void* user) { ++*static_cast<u32*>(user); }, &wakes);
        window.Launch.Events = EventQueue::Sink(queue);
        auto apply = [](Backdrop) { return true; };
        window.UpdateBackdrop(Backdrop::Subtle, true, apply);
        window.CompleteBackdrop(window.Metrics.Token.Backdrop, apply);
        window.RequestBackdrop(Backdrop::Solid, apply);
        const u32 removal = window.Metrics.Token.Backdrop;
        wakes = 0;
        auto fail = [](Backdrop) { return false; };
        window.CompleteBackdrop(removal, fail);
        window.CompleteBackdrop(removal, fail);
        Expect(wakes == 1 && window.Metrics.Token.Backdrop == removal, "request one retry and keep removal pending");
        window.CompleteBackdrop(removal, apply);
        Expect(window.Metrics.Backdrop.Native == Backdrop::Solid, "a later successful presentation completes removal");
        EventQueue::Destroy(queue);
    }

    void Renderer_TransparentFrame_InheritsOnlyClippedOpaqueInteriors()
    {
        using namespace Renderer;
        Internal::InitializeFrameState(g_arena);
        Internal::BeginRecording({ 800, 600 }, 1.5f, { .Alpha = AlphaMode::Premultiplied });
        DrawListEnableClearType();
        const Color white(0xffffff);
        Internal::OpaqueFillRange panel, child;
        Internal::PushOpaqueFillScope(panel);
        PushClipRect({ 10, 10, 120, 100 }, 12, 12, 12, 12);
        FillRect({ 0, 0, 100, 100 }, white, 16, 16, 16, 16);
        PopClipRect();

        Internal::PushOpaqueFillScope(child);
        FillRect({ 0, 0, 200, 200 }, Color(0, 0, 0, 128));
        const Rect32 interior = { 30, 30, 120, 60 };
        Expect(DrawListTextAntialiasing(true, interior) == TextAntialiasing::ClearType, "a covered clip resolves the whole text draw");
        Expect(DrawListTextAntialiasing(false, interior) == TextAntialiasing::Grayscale, "scaled text still uses grayscale");
        Expect(DrawListTextAntialiasing(true, { 0, 0, 120, 60 }) == TextAntialiasing::Adaptive, "partial coverage needs run bounds");
        Expect(!DrawListIsOpaque({ 12, 45, 24, 55 }), "the fill's original scissor still applies");
        Expect(!DrawListIsOpaque({ 15, 15, 22, 24 }), "rounded clip edges are not opaque");
        Expect(!DrawListIsOpaque({ 144, 144, 150, 150 }), "rounded fill edges are not opaque");
        FillRect({ 120, 0, 160, 40 }, white);
        const Rect32f childBounds = { 200, 10, 225, 45 };
        Expect(DrawListIsOpaque(childBounds) && DrawListIsOpaque(PhysicalBounds(interior)), "a child fill keeps its parent's coverage");
        Internal::PopOpaqueFillScope(child);
        Expect(!DrawListIsOpaque(childBounds), "child coverage does not escape the paint scope");
        Internal::PopOpaqueFillScope(panel);

        PushOpacity(0.5f);
        FillRect({ 0, 0, 400, 360 }, white);
        PopOpacity();
        Expect(DrawListTextAntialiasing(true, interior) == TextAntialiasing::Grayscale, "inherited opacity prevents a guarantee");
        FillRect({ 0, 0, 400, 360 }, white, 16, 16, 16, 16);
        Expect(DrawListIsOpaque({ 30, 30, 520, 440 }), "split fills retain opaque interiors");
        Internal::ShutdownFrameState();
    }

    void Renderer_ShaderBatching_PreservesOpaqueFillCoverage()
    {
        using namespace Renderer;
        Internal::InitializeFrameState(g_arena);
        Internal::BeginRecording({ 64, 16 }, 1, { .Alpha = AlphaMode::Premultiplied });
        DrawListEnableClearType();
        const u8 code[] = { 1 };
        const auto shader = Internal::MakeShader({ code, sizeof(code), 1, false }, nullptr, 0, nullptr, 0);
        DrawShader(shader, { 0, 0, 16, 16 });
        FillRect({ 16, 0, 32, 16 }, Color(0xffffff));
        Internal::OpaqueFillRange parent;
        Internal::PushOpaqueFillScope(parent);
        FillRect({ 32, 0, 48, 16 }, Color(0xffffff));
        DrawShader(shader, { 48, 0, 64, 16 });

        const auto& commands = Internal::CurrentDrawList().Commands;
        Expect(commands.Count == 2 && commands.Data[0].Count == 2, "the second shader batches across both fills");
        Expect(DrawListIsOpaque({ 32, 0, 48, 16 }), "the child fill still covers its original bounds");
        Internal::PopOpaqueFillScope(parent);
        Expect(DrawListIsOpaque({ 16, 0, 32, 16 }), "the parent fill survives reordering");
        Expect(!DrawListIsOpaque({ 48, 0, 64, 16 }), "the moved shader is not an opaque fill");
        Internal::ShutdownFrameState();
    }

    void Renderer_AdjacentRings_BatchSeparatelyFromFills()
    {
        Renderer::Internal::InitializeFrameState(g_arena);
        Renderer::Internal::BeginRecording({ 64, 32 }, 1, {});
        const Color white(255, 255, 255);
        Renderer::FillRect({ 0, 0, 64, 32 }, white);
        Renderer::DrawRingArc(16, 16, 12, 2, 0, 1, white, {});
        Renderer::DrawRingArc(48, 16, 12, 2, 0, -2, white, {});
        Renderer::FillRect({ 0, 0, 8, 8 }, white);

        const auto& commands = Renderer::Internal::CurrentDrawList().Commands;
        Expect(commands.Count == 3 && commands.Data[0].Mode == Renderer::QuadMode::Standard
                   && commands.Data[1].Mode == Renderer::QuadMode::Ring && commands.Data[1].Count == 2
                   && commands.Data[2].Mode == Renderer::QuadMode::Standard && commands.Data[2].Start == 3,
            "adjacent rings batch together without absorbing the surrounding fills");
        Renderer::Internal::ShutdownFrameState();
    }

    void Renderer_ShaderSlots_AllocateOnFirstRecordedPassAndReuseAcrossFrames()
    {
        Renderer::Internal::InitializeFrameState(g_arena);
        const auto& slots = Renderer::Internal::CurrentDrawList().ShaderSlots;
        Renderer::Internal::BeginRecording({ 16, 16 }, 1, {});
        Renderer::FillRect({ 0, 0, 16, 16 }, Color(255, 255, 255));
        const u8 code[] = { 1 };
        const auto shader = Renderer::Internal::MakeShader({ code, sizeof(code), 1, false }, nullptr, 0, nullptr, 0);
        Renderer::DrawShader(shader, { 16, 0, 32, 16 });
        Expect(!slots.OwnedArena, "ordinary draws and culled shaders do not allocate shader storage");

        Renderer::DrawShader(shader, { 0, 0, 16, 16 });
        const auto* storage = slots.Data;
        Expect(storage && slots.Count, "the first visible pass allocates shader storage");
        Renderer::Internal::EndRecording();
        Renderer::Internal::BeginRecording({ 16, 16 }, 1, {});
        Expect(slots.Data == storage && !slots.Count, "a new frame clears shader data without releasing its storage");
        Renderer::Internal::EndRecording();
        Renderer::Internal::ShutdownFrameState();
    }

    struct PathMesh
    {
        u32 Capacity;
        Rect32 Clip;
        SArray<Renderer::PathInternal::MeshVertex> Vertices = {};
        SArray<u32> Indices = {};

        bool Build(Renderer::PathView view, const Renderer::PathStyle& style, bool snap = true)
        {
            Vertices = SArray_Make<Renderer::PathInternal::MeshVertex>(g_arena, Capacity);
            Indices = SArray_Make<u32>(g_arena, Capacity * 2);
            Renderer::PathInternal::MeshWriter writer(&Vertices, &Indices);
            return Renderer::PathInternal::Tessellate(g_arena, view, style, Matrix3x2{}, 1.0f, 1.0f, Clip, &writer, snap);
        }
    };

    void PathStroke_PixelSnapping_PreservesAntialiasingWhenUnsnapped()
    {
        PathMesh mesh{ 64, { 0, 0, 200, 200 } };
        const Color white(255, 255, 255, 255);
        Renderer::PathBuilder horiz(g_arena, 4);
        horiz.MoveTo(10.0f, 20.0f).LineTo(90.0f, 20.0f);
        auto bounds = [&](bool opaqueOnly = false)
        {
            struct Bounds { f32 Top = 1e9f, Bottom = -1e9f; } result;
            for (u32 i = 0; i < mesh.Vertices.Count; ++i)
            {
                const auto& vertex = mesh.Vertices.Data[i];
                if (opaqueOnly && (vertex.Color & 0xFFu) != 255u) continue;
                result.Top = min(result.Top, vertex.Y);
                result.Bottom = max(result.Bottom, vertex.Y);
            }
            return result;
        };
        Expect(mesh.Build(horiz.View(), Renderer::PathStyle{}.Stroke(white, 1.5f)), "unsnapped 1.5 px stroke tessellates");
        const auto core = bounds(true);
        const auto outer = bounds();
        Expect(fabsf(core.Top - 19.75f) < 0.01f && fabsf(core.Bottom - 20.25f) < 0.01f,
            "unsnapped 1.5 px stroke insets opaque core by 0.5 px per side");
        Expect(fabsf(outer.Top - 18.75f) < 0.01f && fabsf(outer.Bottom - 21.25f) < 0.01f,
            "unsnapped 1.5 px stroke outer AA fringe spans nominal width + 1 px");

        Renderer::PathBuilder diag(g_arena, 4);
        diag.MoveTo(10.0f, 10.0f).LineTo(90.0f, 40.0f);
        auto peakAlpha = [&](f32 width)
        {
            Expect(mesh.Build(diag.View(), Renderer::PathStyle{}.Stroke(white, width)) && mesh.Vertices.Count, "diagonal stroke tessellates");
            u32 alpha = 0;
            for (u32 i = 0; i < mesh.Vertices.Count; ++i) alpha = max(alpha, mesh.Vertices.Data[i].Color & 0xFFu);
            return alpha;
        };
        Expect(peakAlpha(1.0f) == 255u, "1.0 px stroke keeps full peak alpha");
        const u32 half = peakAlpha(0.5f);
        Expect(half >= 125u && half <= 130u, "0.5 px hairline scales peak alpha to ~50%");

        const auto aligned = Renderer::PathStyle{}.Stroke(white, 1.0f).AlignStrokeToPixelGrid();
        Expect(mesh.Build(horiz.View(), aligned), "snapped 1.0 px horizontal stroke tessellates");
        const auto snapped = bounds();
        Expect(fabsf(snapped.Bottom - snapped.Top - 1.0f) < 0.01f, "snapped 1.0 px horizontal stroke stays 1 px crisp");
        Expect(mesh.Build(horiz.View(), aligned, false), "1.0 px horizontal stroke with allowPixelSnapping=false tessellates");
        const auto unsnapped = bounds();
        Expect(fabsf(unsnapped.Bottom - unsnapped.Top - 2.01f) < 0.01f, "disabling pixel snapping keeps the AA fringe");
    }

    void Path_OscillatingEdges_KeepTessellationBounded()
    {
        PathMesh mesh{ 256, { 0, 0, 1200, 1200 } };
        const auto fill = Renderer::PathStyle{}.Fill(Color(255, 255, 255, 255));
        auto coreSignedArea = [&]
        {
            const auto& verts = mesh.Vertices;
            const auto& indices = mesh.Indices;
            f64 area = 0.0;
            for (u32 i = 0; i + 2 < indices.Count; i += 3)
            {
                const auto& a = verts.Data[indices.Data[i]];
                const auto& b = verts.Data[indices.Data[i + 1]];
                const auto& c = verts.Data[indices.Data[i + 2]];
                if ((a.Color & 0xFFu) == 0 || (b.Color & 0xFFu) == 0 || (c.Color & 0xFFu) == 0) continue;
                area += 0.5 * ((f64)(b.X - a.X) * (f64)(c.Y - a.Y) - (f64)(b.Y - a.Y) * (f64)(c.X - a.X));
            }
            return area;
        };

        constexpr u32 c_points = 512;
        Renderer::PathBuilder horizArea(g_arena, c_points + 4);
        horizArea.MoveTo(10.0f, 310.0f);
        f64 expectedArea = 0.0;
        f32 prevX = 10.0f;
        f32 prevY = 0.0f;
        for (u32 i = 0; i < c_points; ++i)
        {
            const f32 x = 10.0f + (f32)i * 2.0f;
            const f32 y = (i & 1) ? 100.0f + (f32)(i % 37) : 220.0f - (f32)(i % 29);
            horizArea.LineTo(x, y);
            if (i > 0) expectedArea += 0.5 * ((310.0 - (f64)prevY) + (310.0 - (f64)y)) * (f64)(x - prevX);
            prevX = x;
            prevY = y;
        }
        horizArea.LineTo(prevX, 310.0f).Close();

        Expect(mesh.Build(horizArea.View(), fill), "horizontal oscillating area tessellates");
        Expect(mesh.Indices.Count / 3 < c_points * 8, "horizontal oscillating area emits linear O(N) triangles");
        Expect(fabs(coreSignedArea() - expectedArea) < 1.0, "transposed X-sweep fill preserves exact positive CW winding and area");

        Renderer::PathBuilder diagSaw(g_arena, c_points + 4);
        diagSaw.MoveTo(50.0f, 50.0f);
        for (u32 i = 0; i < c_points; ++i)
        {
            const f32 s = (f32)i * 1.5f;
            const f32 offset = (i & 1) ? 40.0f + (f32)(i % 19) : -40.0f - (f32)(i % 17);
            const f32 x = 120.0f + s + offset;
            const f32 y = 120.0f + s - offset;
            diagSaw.LineTo(x, y);
        }
        diagSaw.LineTo(120.0f + (f32)c_points * 1.5f + 100.0f, 120.0f + (f32)c_points * 1.5f + 100.0f).Close();
        Expect(mesh.Build(diagSaw.View(), fill), "diagonal oscillating sawtooth tessellates");
        Expect(mesh.Indices.Count / 3 < c_points * 16, "diagonal oscillating sawtooth avoids O(N^2) span splits");

        Renderer::PathBuilder spiky(g_arena, c_points + 2);
        for (u32 i = 0; i < c_points; ++i)
        {
            const f32 x = 20.0f + (f32)i * 0.5f;
            const f32 y = (i & 1) ? 40.0f + (f32)(i % 11) : 240.0f - (f32)(i % 13);
            if (i == 0) spiky.MoveTo(x, y);
            else spiky.LineTo(x, y);
        }
        Expect(mesh.Build(spiky.View(), Renderer::PathStyle{}.Stroke(Color(255, 255, 255, 255), 2.0f)),
            "opaque spiky hairpin stroke tessellates");
        Expect(mesh.Indices.Count / 3 < c_points * 16, "opaque hairpin stroke uses direct O(N) core path");

        Expect(mesh.Build(spiky.View(), Renderer::PathStyle{}.Stroke(Color(255, 255, 255, 128), 2.0f)),
            "translucent spiky hairpin stroke tessellates");
        Expect(mesh.Indices.Count / 3 < c_points * 32, "translucent hairpin stroke avoids O(N^2) trapezoid blowup");
    }
}
