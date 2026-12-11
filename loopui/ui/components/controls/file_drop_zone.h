#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"
#include "loopui/platform/icons/icons.h"

namespace UI
{
    struct FileDropZoneOptions : OptionsBase<FileDropZoneOptions, OptionCap::Control>
    {
        Icons::Icon _Icon = {};
        SString _Title = {};
        SString _Description = {};
        SString _BrowseLabel = {};
        SString _AcceptExtensions = {};
        u32 _DropKinds = ::Input::DropKind::Files;
        ValidationState _Status = ValidationState::None;

        FileDropZoneOptions& Icon(Icons::Icon icon)
        {
            _Icon = icon;
            return *this;
        }
        FileDropZoneOptions& Title(SString title)
        {
            _Title = title;
            return *this;
        }
        FileDropZoneOptions& Description(SString description)
        {
            _Description = description;
            return *this;
        }
        FileDropZoneOptions& BrowseLabel(SString label)
        {
            _BrowseLabel = label;
            return *this;
        }
        // Comma-separated file extensions (e.g. ".png,.jpg,.pdf"). Empty accepts all files.
        FileDropZoneOptions& AcceptExtensions(SString extensions)
        {
            _AcceptExtensions = extensions;
            return *this;
        }
        FileDropZoneOptions& DropKinds(u32 kinds)
        {
            _DropKinds = kinds & ::Input::DropKind::All;
            return *this;
        }
        FileDropZoneOptions& Status(ValidationState status)
        {
            _Status = status;
            return *this;
        }
    };

    struct FileDropZoneResult : ElementResult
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

    FileDropZoneResult FileDropZone(const SChar* id, const FileDropZoneOptions& options = {});
}
