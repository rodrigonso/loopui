#include "loopui/loopui.h"

namespace App
{
    namespace
    {
        struct Sample
        {
            const SChar* Id;
            SString Label;
            u16 X, Y, Width, Height, Radius;
            bool Clear;
        };

        Image::Handle background;
        SArray<Sample> samples;

        Sample ReadSample(SArena* arena, const Json::Value& sample)
        {
            const auto field = [&](const SChar* key) { return Json::Get(&sample, key); };
            const auto number = [&](const SChar* key) {
                const auto* value = field(key);
                const u32 n = Json::AsUInt(value, UINT32_MAX);
                S_FAIL_IF(n > UINT16_MAX || n != Json::AsNumber(value), S("Invalid glass sample geometry"));
                return (u16)n;
            };
            const auto* id = Json::AsString(field(S("id")));
            const auto* label = field(S("label"));
            const auto* clear = field(S("clear"));
            S_FAIL_IF(!*id || !Json::IsString(label) || !Json::IsBool(clear), S("Invalid glass sample"));
            return { id, SString_FromCStr(arena, Json::AsString(label)), number(S("x")), number(S("y")),
                number(S("width")), number(S("height")), number(S("radius")), Json::AsBool(clear) };
        }

        void Surface(const Sample& sample)
        {
            const bool compact = sample.Height <= 64;
            auto options = UI::ElementOptions{}.Position(UI::Position::Absolute)
                .Inset(UI::Inset(sample.Y, UI::InsetAuto, UI::InsetAuto, sample.X))
                .Width(UI::SizePixels(sample.Width)).Height(UI::SizePixels(sample.Height)).BorderRadius(UI::BorderRadius(sample.Radius))
                .Row().JustifyContent(UI::JustifyContent::Center).AlignItems(UI::AlignItems::Center)
                .BoxShadow(UI::Theme::Shadow(compact ? UI::Theme::Elevation::Raised : UI::Theme::Elevation::Floating));
            if (sample.Clear) options.SurfaceBackground(UI::LiquidGlassStyle::Clear());
            else options.SurfaceBackground();
            UI::BeginContainer(sample.Id, options);
            if (!SString_IsEmpty(sample.Label))
            {
                if (compact) UI::Button::Build(S("action"), sample.Label, UI::Button::Options{}.Ghost().FontSize(14));
                else UI::Text(S("title"), sample.Label, UI::TextOptions{}.FontSize(14).FontWeight(Renderer::FontWeight::SemiBold));
            }
            else
            {
                const bool single = sample.Width == sample.Height;
                const auto icon = UI::Button::Options{}.Ghost().Padding(UI::Padding(0))
                    .Width(UI::SizePixels(single ? sample.Width : sample.Width / 3)).Height(UI::SizePixels(sample.Height));
                if (!single) UI::Button::BuildIcon(S("out"), UI::IconId::ZoomOut, icon);
                UI::Button::BuildIcon(S("magnifier"), UI::IconId::Search, icon);
                if (!single) UI::Button::BuildIcon(S("in"), UI::IconId::ZoomIn, icon);
            }
            UI::EndContainer();
        }
    }

    void Configure(Host::Config& config)
    {
        config.AppName = S("GlassComparisonApp");
        config.Automation = Host::AutomationMode::Launch;
    }

    void Initialize(SArena* arena, SArena* scratch, const SChar* data)
    {
        u8* bytes = nullptr;
        u64 count = 0;
        Json::Value scene;
        S_FAIL_IF(!data || !FileSystem::ReadEntireFile(FileSystem::JoinPath(scratch, data, S("scene.json")), scratch, &bytes, &count, 65536)
            || !Json::FromUtf8(arena, (const char*)bytes, (u32)count, &scene) || !Json::IsArray(&scene) || !scene.ArrayValue.Count,
            S("Run tests/glass/run.sh to generate the native reference scene"));
        samples = SArray_Make<Sample>(arena, scene.ArrayValue.Count);
        for (u32 i = 0; i < scene.ArrayValue.Count; ++i) SArray_Push(&samples, ReadSample(arena, scene.ArrayValue.Items[i]));
        const auto loaded = Image::LoadFromFile(FileSystem::JoinPath(scratch, data, S("background.png")));
        S_FAIL_IF(!loaded.Succeeded(), S("Cannot load the reference backdrop"));
        background = loaded.Image;
        UI::Settings::SetSurfaceAppearance(UI::SurfaceAppearance::LiquidGlass);
    }

    void Begin() {}

    void Build()
    {
        UI::Image(S("background"), background, UI::ImageOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Fit(UI::ImageFit::Fill));
        for (u32 i = 0; i < samples.Count; ++i) Surface(samples.Data[i]);
    }

    void End() {}
    void Shutdown() { Image::Release(&background); }
}
