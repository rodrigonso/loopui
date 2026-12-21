#pragma once
#include "loopui/ui/components/composites/overlays/overlay.h"
#include "loopui/ui/components/internal/state_pool.h"

#define LOOPUI_DEFINE_OVERLAY_STATE(BaseType, PoolName)                                    \
    struct State : BaseType                                                                \
    {                                                                                      \
    };                                                                                     \
    namespace                                                                              \
    {                                                                                      \
        void DestroyOverlayState(State* state) { Overlay::Reset(state); }                  \
        UI::Internal::StatePool<State, DestroyOverlayState> g_statePool(PoolName);         \
    }                                                                                      \
    State* MakeState() { return g_statePool.Alloc(); }                                     \
    void ReleaseState(State* state) { g_statePool.Free(state); }                           \
    void Open(State* state) { Overlay::Open(state); }                                      \
    void Close(State* state) { Overlay::Close(state); }                                    \
    void Toggle(State* state) { Overlay::Toggle(state); }                                  \
    void Reset(State* state) { Overlay::Reset(state); }                                    \
    bool IsOpen(const State* state) { return Overlay::IsOpen(state); }

namespace UI::Overlay::Internal
{
    inline bool AdvancePresence(Animation::Float& presence, bool visible, f32 enterMs = Motion::Enter, f32 durationScale = 1.0f)
    {
        Animation::To(&presence, visible ? 1.0f : 0.0f, (visible ? enterMs : Motion::Exit) * durationScale);
        return visible || !presence.Finished;
    }

    Element& BeginFlyout(const SChar* id, FlyoutState* state, const FlyoutParams& params, const FlyoutOptions& options,
        const ElementType& type, f32 durationScale);

    struct Scope
    {
        const void* Previous = nullptr;
        bool Active = false;
        void Push();
        void Pop();
    };

    struct PanelFrame
    {
        Scope Build = {};
        Element* Scrim = nullptr;
        SString Title = {};
        ComponentSize Size = ComponentSize::Medium;
        Edges Inset = {};
        u16 Gap = 0;
        u8 Side = 0;
        u8 Emitted : 1 = false;
        u8 Closed : 1 = false;
        u8 Dismissable : 1 = false;
        u8 LightDismiss : 1 = false;
        u8 BodyOpen : 1 = false;
        u8 FooterOpen : 1 = false;
        u8 HasFooter : 1 = false;

        bool AcceptsContent() const { return Build.Active && Emitted; }
    };

    void ApplyPanelShell(ElementOptions* panel);
    void BeginBody(PanelFrame* frame, const ElementOptions& viewport, const ElementOptions& content);
    ElementOptions BodyViewport(const ElementOptionsData& options);
    ElementOptions BodyContent(const ElementOptionsData& options, u16 gap);
    Element& BeginFooter(PanelFrame* frame, const ElementOptions& options);
    void EndFooter(PanelFrame* frame);

    bool AcceptsContent(const PanelState* state);
    PanelFrame* GetPanelFrame(const PanelState* state);
    PanelFrame* BeginScrimPanel(const SChar* id, PanelState* state, const SChar* title, Opt<ComponentSize> size, bool scrim,
        bool dismissable, bool lightDismiss, f32* outPresence);
    void AttachPanel(PanelState* state, PanelFrame* frame, Element* panel);
    bool EndScrimPanel(PanelState* state, ElementResult* outBase);
    bool PointerOver(const Element* element);
}

namespace UI::HoverIntent
{
    enum class Axis : u8 { Horizontal, Vertical };

    struct State
    {
        Point32 Position = {};
        Point32 Origin = {};
        f64 Progress = 0;
        u64 DeadlineUs = 0;
    };

    // Sample once before processing rows. Pending decisions also run on stationary frames.
    bool Track(State* state);
    bool Wait(State* state, u64 delayUs);
    bool ShouldDefer(State* state, Rect32 panel, Axis axis);
    void Reset(State* state);
}
