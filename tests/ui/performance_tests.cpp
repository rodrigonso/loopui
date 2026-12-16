#include "tests/ui/interaction_app.h"
#include "loopui/ui/components/controls/accordion.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/shader.h"
#include "loopui/ui/settings.h"
#include "loopui_shaders/Blur.h"
#include "loopui_shaders/Spectrum.h"

namespace UiTests
{
    void Perf_ScopedCounts_ReportWorkAndValidationErrors()
    {
        Session* app = Open<0>();
        DO(app->Engine, "perf --reset");
        DO(app->Engine, "query");
        DO(app->Engine, "perf frames == 0");
        DO(app->Engine, "perf elements.built == 0");
        DO(app->Engine, "wait --frames 5");
        DO(app->Engine, "perf frames == 5");
        DO(app->Engine, "perf elements.created == 0");
        DO(app->Engine, "perf count elements.built == 5");
        DO(app->Engine, "perf count text.shaped == 0");
        DO(app->Engine, "perf root elements.built > 25");

        DO(app->Engine, "click increment --wait");
        DO(app->Engine, "perf count elements.created == 0");
        DO(app->Engine, "perf --reset");
        DO(app->Engine, "perf frames == 0");

        const Json::Value& failed = FAILS(app->Engine, "perf root elements.built > 0", "assertion_failed");
        const Json::Value* busiest = ErrorDetail(failed, S("busiest"));
        CHECK(busiest == nullptr);
        DO(app->Engine, "wait --frames 2");
        const Json::Value& counted = FAILS(app->Engine, "perf elements.built == 0", "assertion_failed");
        busiest = ErrorDetail(counted, S("busiest"));
        CHECK(busiest && Json::IsArray(busiest) && busiest->ArrayValue.Count == 5);

        const Json::Value* report = Automation::Result(DO(app->Engine, "perf --top 2 --by layout.computed"));
        const Json::Value* top = report ? Json::Get(report, S("busiest")) : nullptr;
        CHECK(top && Json::IsArray(top) && top->ArrayValue.Count == 2);
        CHECK(report && Json::Get(report, S("timings")));
        const Json::Value* scoped = Automation::Result(DO(app->Engine, "perf count"));
        CHECK(scoped && Json::Get(scoped, S("target")) && !Json::Get(scoped, S("timings")));

        const Json::Value& unknown = FAILS(app->Engine, "perf layout.compute == 0", "unknown_property");
        const Json::Value* suggestion = ErrorDetail(unknown, S("suggestion"));
        CHECK(suggestion && IsText(suggestion, S("layout.computed")));
        FAILS(app->Engine, "perf timings.cpuMs < 100", "invalid_arguments");
        FAILS(app->Engine, "perf elements contains 1", "invalid_arguments");
        FAILS(app->Engine, "perf --reset --top 2", "invalid_arguments");
        FAILS(app->Engine, "perf elements.built == 0 --top 2", "invalid_arguments");
        FAILS(app->Engine, "perf --by layout", "invalid_arguments");
        Close(app);
    }

    struct PerfShaderApp
    {
        static inline bool HalfFloat = false;

        static void Build()
        {
            if (UI::Settings::IsMotionReduced()) return;
            const auto source = HalfFloat ? Renderer::ShaderSource().AtScale(0.5f).WithFormat(Renderer::ShaderFormat::RGBA16Float) : Renderer::ShaderSource();
            UI::Shader(S("panel"), Shaders::Spectrum(), UI::ElementOptions{}
                .Width(UI::SizePixels(15)).Height(UI::SizePixels(9)).BackdropShader(Shaders::Blur({ .source = source }).AtScale(0.5f)));
        }
    };

    void Perf_Shaders_CountPassesAndTrackPooledTexturesAcrossResets()
    {
        Session* app = OpenFor<PerfShaderApp>();
        auto* engine = app->Engine;
        DO(engine, "wait --frames 2");
        DO(engine, "perf --reset");

        // A 15x9 snapshot, an 8x5 blur and its composite, then a direct 15x9 shader.
        DO(engine, "prefer motion full");
        DO(engine, "perf shader.pipelineCreates == 2");
        DO(engine, "perf shader.surfaceCreates == 2");
        DO(engine, "perf memory.shaderTextures == 700");
        DO(engine, "perf memory.shaderTexturesPeak == 700");

        DO(engine, "perf --reset");
        DO(engine, "perf shader.passes == 0");
        DO(engine, "perf memory.shaderTextures == 700");
        DO(engine, "perf memory.shaderTexturesPeak == 700");
        DO(engine, "wait --frames 2");
        DO(engine, "perf shader.passes == 4");
        DO(engine, "perf shader.pixels == 350");
        DO(engine, "perf shader.snapshots == 2");
        DO(engine, "perf shader.pipelineCreates == 0");
        DO(engine, "perf shader.surfaceCreates == 0");
        DO(engine, "perf shader.surfaceReuses == 4");

        DO(engine, "prefer motion reduced");
        DO(engine, "wait --frames 1");
        DO(engine, "perf shader.surfaceReleases == 2");
        DO(engine, "perf memory.shaderTextures == 0");
        DO(engine, "perf memory.shaderTexturesPeak == 700");
        DO(engine, "perf --reset");
        DO(engine, "perf memory.shaderTexturesPeak == 0");

        // Same 8x5 extent for both passes, but the snapshot uses eight bytes per pixel.
        PerfShaderApp::HalfFloat = true;
        DO(engine, "prefer motion full");
        DO(engine, "perf memory.shaderTextures == 480");
        DO(engine, "perf --reset");
        DO(engine, "wait --frames 2");
        DO(engine, "perf shader.surfaceReuses == 4");
        DO(engine, "perf memory.shaderTexturesPeak == 480");
        PerfShaderApp::HalfFloat = false;
        Close(app);
    }

    struct PerfStateLifecycleApp
    {
        static inline UI::Accordion::State* Owned = nullptr;

        static void Initialize(SArena*, SArena*, const SChar*) { Owned = nullptr; }

        static void Shutdown()
        {
            UI::Accordion::ReleaseState(Owned);
            Owned = nullptr;
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Gap(8));
            if (UI::Button::Build(S("add"), SString_Literal(frame, S("Add"))).Activated() && !Owned)
                Owned = UI::Accordion::MakeState();
            if (UI::Button::Build(S("remove"), SString_Literal(frame, S("Remove"))).Activated() && Owned)
            {
                UI::Accordion::ReleaseState(Owned);
                Owned = nullptr;
            }
            if (Owned)
            {
                UI::Accordion::Begin(S("acc"), Owned);
                UI::Accordion::End(Owned);
            }
            UI::EndContainer();
        }
    };

    void Perf_StateLifecycle_ReportsLivePoolsAndDeltas()
    {
        Session* app = OpenFor<PerfStateLifecycleApp>();
        DO(app->Engine, "wait");
        DO(app->Engine, "perf --reset");
        DO(app->Engine, "perf states.live == 0");
        DO(app->Engine, "perf states.change == 0");

        DO(app->Engine, "click add --wait");
        DO(app->Engine, "perf states.created == 1");
        DO(app->Engine, "perf states.released == 0");
        DO(app->Engine, "perf states.change == 1");
        DO(app->Engine, "perf states.live == 1");

        const Json::Value* report = Automation::Result(DO(app->Engine, "perf"));
        const Json::Value* memory = report ? Json::Get(report, S("memory")) : nullptr;
        CHECK(memory && Json::Get(memory, S("framePeak")) && Json::Get(memory, S("committed")) && Json::Get(memory, S("committedChange")));
        const Json::Value* pools = memory ? Json::Get(memory, S("pools")) : nullptr;
        CHECK(pools && Json::IsArray(pools) && pools->ArrayValue.Count > 0);
        bool sawStatePool = false, sawElementPool = false;
        for (u32 i = 0; pools && i < pools->ArrayValue.Count; ++i)
        {
            const Json::Value* entry = &pools->ArrayValue.Items[i];
            const Json::Value* name = Json::Get(entry, S("name"));
            const Json::Value* kind = Json::Get(entry, S("kind"));
            const Json::Value* live = Json::Get(entry, S("live"));
            const Json::Value* committed = Json::Get(entry, S("committed"));
            if (IsText(kind, S("state")) && IsText(name, S("UI::Accordion::State")) && live && Json::AsUInt(live) == 1 && committed && Json::AsUInt(committed) > 0)
                sawStatePool = true;
            if (IsText(kind, S("element")) && live && Json::AsUInt(live) > 0)
                sawElementPool = true;
        }
        CHECK(sawStatePool && sawElementPool);

        DO(app->Engine, "click remove --wait");
        DO(app->Engine, "perf states.released == 1");
        DO(app->Engine, "perf states.change == 0");
        DO(app->Engine, "perf states.live == 0");

        DO(app->Engine, "wait --frames 2");
        DO(app->Engine, "perf states.live == 0");
        Close(app);
    }
}
