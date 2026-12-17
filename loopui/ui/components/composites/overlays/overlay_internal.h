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
    inline bool AdvancePresence(Animation::Float& presence, bool visible, f32 enterMs = Motion::Enter)
    {
        Animation::To(&presence, visible ? 1.0f : 0.0f, visible ? enterMs : Motion::Exit);
        return visible || !presence.Finished;
    }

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
