#pragma once
#include "loopui/ui/components/component.h"
#include "loopui/core/types/sstring.h"
#include "loopui/platform/icons/icons.h"

namespace UI::FileDropZone
{
    struct Options : OptionsBase<Options, OptionCap::Control>
    {
        Icons::Icon _Icon = {};
        SString _Title = {};
        SString _Description = {};
        SString _BrowseLabel = {};
        SString _AcceptExtensions = {};
        u32 _DropKinds = ::Input::DropKind::Files;
        ValidationState _Status = ValidationState::None;

        Options& Icon(Icons::Icon icon)
        {
            _Icon = icon;
            return *this;
        }
        Options& Title(SString title)
        {
            _Title = title;
            return *this;
        }
        Options& Description(SString description)
        {
            _Description = description;
            return *this;
        }
        Options& BrowseLabel(SString label)
        {
            _BrowseLabel = label;
            return *this;
        }
        // Comma-separated file extensions (e.g. ".png,.jpg,.pdf"). Empty accepts all files.
        Options& AcceptExtensions(SString extensions)
        {
            _AcceptExtensions = extensions;
            return *this;
        }
        Options& DropKinds(u32 kinds)
        {
            _DropKinds = kinds & ::Input::DropKind::All;
            return *this;
        }
        Options& Status(ValidationState status)
        {
            _Status = status;
            return *this;
        }
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("fileDropZone");
        struct Data
        {
            SString Title = {};
            SString Description = {};
            ValidationState Status = ValidationState::None;
            u32 DropKinds = 0;
            u32 AcceptedCount = 0;
            u32 RejectedCount = 0;
            Color DashColor = {};
            u8 Dashed : 1 = true;
            u8 DragActive : 1 = false;
            u8 DragOver : 1 = false;
            ComponentSize Size = ComponentSize::Medium;
            SString BrowseLabel = {};
            SString AcceptExtensions = {};
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        const ::Input::DropPayload* Payload = nullptr;
        const SChar* const* Files = nullptr;
        u32 FileCount = 0;
        u32 RejectedCount = 0;
        u8 BrowseClicked : 1 = false;
        u8 DragActive : 1 = false;
        u8 DragOver : 1 = false;
    };

    Element& Begin(const SChar* id, const Options& options = {});
    Result End();

    Result Build(const SChar* id, const Options& options = {});
}
