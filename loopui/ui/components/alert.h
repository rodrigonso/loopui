#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"

namespace UI
{
    enum class AlertKind : u8
    {
        Info = 0,
        Success,
        Warning,
        Danger,
    };

    struct AlertOptions : ElementOptions
    {
        S_UI_NO_TEXT_BUILDERS
        S_UI_BOX_BUILDERS(AlertOptions)
        S_UI_PLACE_BUILDERS(AlertOptions)
        S_UI_SURFACE_BUILDERS(AlertOptions)
        S_UI_INTERACTION_BUILDERS(AlertOptions)
        S_UI_SIZE_BUILDERS(AlertOptions)
        S_UI_NO_DIRECTION_BUILDERS
        S_UI_NO_ARRANGE_BUILDERS
        AlertKind _Kind = AlertKind::Info;
        SString _ActionLabel = {};
        TextOptions _Title = {};
        TextOptions _Message = {};
        u8 _Dismissible : 1 = false;
        u8 _Banner : 1 = false;

        AlertOptions& Kind(AlertKind k)
        {
            _Kind = k;
            return *this;
        }
        AlertOptions& Info()
        {
            _Kind = AlertKind::Info;
            return *this;
        }
        AlertOptions& Success()
        {
            _Kind = AlertKind::Success;
            return *this;
        }
        AlertOptions& Warning()
        {
            _Kind = AlertKind::Warning;
            return *this;
        }
        AlertOptions& Danger()
        {
            _Kind = AlertKind::Danger;
            return *this;
        }
        // A button at the trailing end that reports ActionActivated. Empty means none.
        AlertOptions& ActionLabel(SString label)
        {
            _ActionLabel = label;
            return *this;
        }
        // A close button that reports Dismissed. The caller stops building the alert.
        AlertOptions& Dismissible(bool v = true)
        {
            _Dismissible = v;
            return *this;
        }
        // How the title and the message are drawn, over the alert's own bold title and quieter
        // message.
        AlertOptions& Title(const TextOptions& options)
        {
            _Title = options;
            return *this;
        }
        AlertOptions& Message(const TextOptions& options)
        {
            _Message = options;
            return *this;
        }
        // Full width, square and edge to edge, for the top of a page or window.
        AlertOptions& Banner(bool v = true)
        {
            _Banner = v;
            return *this;
        }
    };

    struct AlertResult : ElementResult
    {
        static constexpr const SChar* TypeName = S("alert");
        struct Data
        {
            SString Title = {};
            SString Message = {};
            AlertKind Kind = AlertKind::Info;
            bool Banner = false;
            bool Dismissible = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        u8 Dismissed : 1 = false;
        u8 ActionActivated : 1 = false;
    };

    // A message about the state of something, tinted by its kind. Either text may be empty.
    AlertResult Alert(const SChar* id, SString title, SString message, const AlertOptions& options = {});

    // Alert(...) with .Banner(): full width and square.
    AlertResult Banner(const SChar* id, SString title, SString message, const AlertOptions& options = {});
}
