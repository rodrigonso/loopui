#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"

namespace Desktop
{
    struct RequestId
    {
        u64 Value = 0;
        bool IsValid() const { return Value != 0; }
    };

    enum class Status : u8 { Accepted, Cancelled, Failed, Unsupported };

    struct Result
    {
        RequestId Id = {};
        Status Outcome = Status::Failed;
        u32 NativeError = 0;
        void* UserData = nullptr;
        const SChar* const* Paths = nullptr;
        u32 PathCount = 0;
        u32 ButtonIndex = UINT32_MAX;

        bool Accepted() const { return Outcome == Status::Accepted; }
    };

    using Callback = void (*)(const Result& result);

    struct FileFilter
    {
        const SChar* Name = nullptr;
        const SChar* const* Extensions = nullptr; // Bare extensions, e.g. "png", not "*.png".
        u32 ExtensionCount = 0;
    };

    struct OpenFileOptions
    {
        const SChar* Title = nullptr;
        const SChar* InitialDirectory = nullptr;
        const FileFilter* Filters = nullptr;
        u32 FilterCount = 0;
        bool Multiple = false;
        bool AllowOtherTypes = false;
    };

    struct SaveFileOptions
    {
        const SChar* Title = nullptr;
        const SChar* InitialDirectory = nullptr;
        const SChar* SuggestedName = nullptr;
        const SChar* DefaultExtension = nullptr;
        const FileFilter* Filters = nullptr;
        u32 FilterCount = 0;
        bool AllowOtherTypes = false;
    };

    struct PickFolderOptions
    {
        const SChar* Title = nullptr;
        const SChar* InitialDirectory = nullptr;
        bool Multiple = false;
    };

    enum class MessageKind : u8 { Information, Warning, Error, Question };
    enum class ButtonRole : u8 { Normal, Cancel, Destructive };

    struct MessageButton
    {
        const SChar* Label = nullptr;
        ButtonRole Role = ButtonRole::Normal;
    };

    struct MessageOptions
    {
        const SChar* Title = nullptr;
        const SChar* Message = nullptr;
        const SChar* Detail = nullptr;
        MessageKind Kind = MessageKind::Information;
        const MessageButton* Buttons = nullptr; // Empty uses the system OK button.
        u32 ButtonCount = 0;
        u32 DefaultButton = 0;
    };

    // Frame thread only. Inputs are copied except userData. A valid request completes on a later
    // frame unless its context is destroyed. Result storage lasts through the callback only.
    RequestId OpenFile(const OpenFileOptions& options, Callback callback, void* userData = nullptr);
    RequestId SaveFile(const SaveFileOptions& options, Callback callback, void* userData = nullptr);
    RequestId PickFolder(const PickFolderOptions& options, Callback callback, void* userData = nullptr);
    RequestId ShowMessage(const MessageOptions& options, Callback callback = nullptr, void* userData = nullptr);
    RequestId OpenUrl(const SChar* url, Callback callback = nullptr, void* userData = nullptr);
    RequestId OpenPath(const SChar* path, Callback callback = nullptr, void* userData = nullptr);
    RequestId RevealPath(const SChar* path, Callback callback = nullptr, void* userData = nullptr);
    bool Cancel(RequestId id);
}
