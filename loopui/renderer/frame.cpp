#include "loopui/pch_platform.h"
#include "loopui/renderer/renderer_internal.h"
#include "loopui/renderer/internal/draw_list.h"
#include "loopui/renderer/internal/image_cache.h"
#include "loopui/renderer/internal/shader.h"
#include "loopui/renderer/internal/text.h"

namespace Renderer
{
    void Initialize(SArena* permanentArena)
    {
        S_FAIL_IF(!permanentArena || g_frameState);
        Internal::InitializeFrameState(permanentArena);
        Backend::Initialize(permanentArena);
        GlyphAtlas::Initialize(permanentArena);
        InitializeImageResources(permanentArena);
    }

    void Shutdown()
    {
        if (!g_frameState) return;
        CancelFrame();
        Backend::Drain();
        Text::ClearCache();
        GlyphAtlas::Shutdown();
        ReleaseImageResources();
        ClearShaderResources();
        Backend::Shutdown();
        Internal::ShutdownFrameState();
    }

    void BeginFrame(Target* target, Size32 size, f32 scale, FrameBackground background)
    {
        S_FAIL_IF(!g_frameState || g_frameState->Recording, S("A frame is already being recorded or graphics is not initialized"));
        Internal::BeginRecording(size, scale, background);
        // A zero-sized or unavailable surface still records a frame, but never opens an atlas batch.
        g_frameState->TargetReady = Backend::Prepare(target, size, background);
        if (!g_frameState->TargetReady) return;
        GlyphAtlas::BeginFrame(g_frameState->FrameArena, g_frameState->DpiScale);
        CollectReleasedImageResources();
        TrimShaderResources();
    }

    bool EndFrame(Windowing::FrameToken token)
    {
        S_FAIL_IF(!g_frameState || !g_frameState->Recording, S("No frame is being recorded"));
        if (g_frameState->TargetReady) GlyphAtlas::EndFrame();
        const bool presented = Backend::Submit(token);
        Internal::EndRecording();
        return presented;
    }

    void CancelFrame()
    {
        if (!g_frameState || !g_frameState->Recording) return;
        if (g_frameState->TargetReady)
        {
            GlyphAtlas::EndFrame();
            Backend::Discard();
        }
        Internal::EndRecording();
    }
}
