#include "tests/unit/support.h"
#include "loopui/ui/components/composites/pickers/color_picker.h"

namespace UnitTests
{
    void Color_ThemeSurfaces_PreserveContrast()
    {
        static_assert(Color(0x336699) == Color(0x33, 0x66, 0x99, 0xFF), "Color(0xRRGGBB) is opaque RGB");
        static_assert(Color::Rgb(0x336699) == Color(0x33, 0x66, 0x99, 0xFF), "Color::Rgb reads RRGGBB");
        static_assert(Color::Rgba(0xFF000080) == Color(0xFF, 0x00, 0x00, 0x80), "Color::Rgba reads RRGGBBAA, alpha last");
        static_assert(Color::Rgba(0x00FF00FF) == Color(0x00, 0xFF, 0x00, 0xFF), "Color::Rgba keeps a leading zero red");

        const Color black = Color(0, 0, 0, 255);
        const Color white = Color(255, 255, 255, 255);
        Expect(UI::Theme::TextOn(Color(0xf97316)) == black, "TextOn orange picks black");
        Expect(UI::Theme::TextOn(Color(0x22c55e)) == black, "TextOn green picks black");
        Expect(UI::Theme::TextOn(Color(0x60a5fa)) == black, "TextOn sky picks black");
        Expect(UI::Theme::TextOn(Color(0x2563eb)) == white, "TextOn blue picks white");
        Expect(UI::Theme::TextOn(Color(0xdc2626)) == white, "TextOn red picks white");

        const UI::Theme::Definition dark = UI::Theme::GetBuiltInDark();
        auto over = [](Color bg, Color fg) {
            const f32 a = fg.A / 255.0f;
            return Color((u8)(bg.R * (1.0f - a) + fg.R * a + 0.5f), (u8)(bg.G * (1.0f - a) + fg.G * a + 0.5f),
                (u8)(bg.B * (1.0f - a) + fg.B * a + 0.5f), 255);
        };
        auto luma = [](Color c) { return (u32)c.R + (u32)c.G + (u32)c.B; };
        const Color darkControl = dark.Colors[(u8)UI::Theme::ColorToken::SurfaceControl];
        const Color darkSubtle = dark.Colors[(u8)UI::Theme::ColorToken::SurfaceSubtle];
        const Color darkBackdrops[] = {
            dark.Colors[(u8)UI::Theme::ColorToken::Background],
            dark.Colors[(u8)UI::Theme::ColorToken::Surface],
            dark.Colors[(u8)UI::Theme::ColorToken::SurfaceRaised],
            over(dark.Colors[(u8)UI::Theme::ColorToken::Surface], darkSubtle),
            over(dark.Colors[(u8)UI::Theme::ColorToken::SurfaceRaised], darkSubtle),
        };
        for (Color bg : darkBackdrops)
        {
            Expect(luma(over(bg, darkControl)) > luma(bg), "Dark SurfaceControl composites lighter over every dark surface");
        }
    }

    void ColorPicker_HsvConversion_RoundTripsRgbAndWrapsHue()
    {
        bool exact = true;
        for (u32 r = 0; r < 256; r += 15)
            for (u32 g = 0; g < 256; g += 15)
                for (u32 b = 0; b < 256; b += 15)
                {
                    const Color color((u8)r, (u8)g, (u8)b, 200);
                    exact &= UI::ColorPicker::HsvToRgb(UI::ColorPicker::RgbToHsv(color), 200) == color;
                }
        Expect(exact, "RGB <-> HSV round-trips");
        const UI::ColorPicker::Hsv blue = UI::ColorPicker::RgbToHsv(Color(0, 0, 255));
        Expect(blue.H > 239.9f && blue.H < 240.1f && blue.S == 1.0f && blue.V == 1.0f, "blue HSV");
        Expect(UI::ColorPicker::RgbToHsv(Color(128, 128, 128)).S == 0.0f, "gray has zero saturation");
        Expect(UI::ColorPicker::HsvToRgb({ 120.0f, 1.0f, 1.0f }) == Color(0, 255, 0), "120 deg is green");
        Expect(UI::ColorPicker::HsvToRgb({ 360.0f, 1.0f, 1.0f }) == Color(255, 0, 0), "360 deg wraps to red");
        Expect(UI::ColorPicker::HsvToRgb({ -60.0f, 1.0f, 1.0f }) == Color(255, 0, 255), "-60 deg wraps to magenta");
    }

    void ColorPicker_HexInput_ValidatesAndFormatsChannels()
    {
        Color parsed = {};
        Expect(UI::ColorPicker::ParseColorHex(S(" #1A2b3C "), 9, &parsed) && parsed == Color(0x1A, 0x2B, 0x3C, 255), "ParseColorHex trims and parses #RRGGBB");
        Expect(UI::ColorPicker::ParseColorHex(S("f0a8"), 4, &parsed) && parsed == Color(0xFF, 0x00, 0xAA, 0x88), "ParseColorHex parses RGBA shorthand");
        Expect(!UI::ColorPicker::ParseColorHex(S("#12345"), 6, &parsed) && !UI::ColorPicker::ParseColorHex(S("#12345g"), 7, &parsed), "ParseColorHex rejects invalid hex");
        SChar text[16];
        UI::ColorPicker::FormatColorHex(Color(0x1A, 0x2B, 0x3C, 0x80), true, text, 16);
        Expect(SStr_Compare(text, S("#1A2B3C80")) == 0, "FormatColorHex formats #RRGGBBAA");
    }
}
