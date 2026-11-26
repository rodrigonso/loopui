#pragma once
#include "loopui/core/types/sstring.h"
#include "loopui/ui/ui.h"

namespace UI
{
    struct AppBarOptions : ElementOptions
    {
        S_UI_NO_TEXT_BUILDERS
        S_UI_BOX_BUILDERS(AppBarOptions)
        S_UI_NO_PLACE_BUILDERS
        S_UI_SURFACE_BUILDERS(AppBarOptions)
        S_UI_NO_DIRECTION_BUILDERS
        S_UI_ARRANGE_BUILDERS(AppBarOptions)
        S_UI_INTERACTION_BUILDERS(AppBarOptions)
        S_UI_SIZE_BUILDERS(AppBarOptions)

        AppBarOptions() = default;
        AppBarOptions(const ElementOptions& options) { static_cast<ElementOptions&>(*this) = options; }

        ElementOptions Content = {};
        TextOptions Title = {};

        AppBarOptions& ContentPadding(UI::Padding p)
        {
            Content.Layout.Padding = p;
            return *this;
        }
        AppBarOptions& TitleColor(Color c)
        {
            Title.Text.FontColor = c;
            return *this;
        }
        AppBarOptions& TitleSize(u16 s)
        {
            Title.Text.FontSize = s;
            return *this;
        }
    };

    struct AppBarResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("appBar");
        struct Data
        {
            SString Title = {};
            Windowing::AppBarMetrics Metrics = {};
            bool PlatformControlsRequested = false;
            bool DefaultDragAreaReplaced = false;
            UI::JustifyContent Justify = UI::JustifyContent::Start;
            ElementID LeadingDragArea = 0;
            bool ContentWidthSet = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    u16 AppBarHeight();

    AppBarResult AppBar(const SChar* id, SString title = {}, const AppBarOptions& options = {});
    Element& BeginAppBar(const SChar* id, const AppBarOptions& options = {});
    AppBarResult EndAppBar();
    void AppBarPlatformControls();

    void AppBarDragArea(ElementID id, bool replaceDefault = false);

    void AddAppBarControlArea(Rect32 area);

    void AddAppBarDragArea(Rect32 area);
}
