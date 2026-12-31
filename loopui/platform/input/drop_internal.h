#pragma once
#include "loopui/core/types/synchronization.h"
#include "loopui/platform/input/drop.h"
#include "loopui/platform/input/sink_internal.h"

struct SArena;

namespace Input::Internal::Drop
{
    DropPayload* Create();
    void Release(DropPayload* payload);

    DropSummary Summarize(const DropPayload* payload);

    bool AddFile(DropPayload* payload, const SChar* path, u32 length);
    bool AddUrl(DropPayload* payload, const SChar* url, u32 length);
    bool SetText(DropPayload* payload, const SChar* text, u32 length);
    bool SetHtml(DropPayload* payload, const SChar* html, u32 length, const SChar* sourceUrl, u32 sourceUrlLength);
    bool AddVirtualFile(DropPayload* payload, const SChar* name, u32 nameLength, u64 size, u8** outBytes);
    bool SetImagePng(DropPayload* payload, const u8* png, u32 size);

    bool ReadPngSize(const u8* png, u32 size, u32* outWidth, u32* outHeight);

    struct HtmlClip
    {
        u32 FragmentStart = 0;
        u32 FragmentEnd = 0;
        u32 SourceUrlStart = 0;
        u32 SourceUrlEnd = 0;
    };
    bool ParseHtmlClip(const char* data, u32 size, HtmlClip* outClip);

    bool DecodeDib(SArena* arena, const u8* dib, u32 size, u32* outWidth, u32* outHeight, u8** outPixels);

    struct Feedback
    {
        u32 AcceptedKinds = 0;
        u32 Posted = 0;
        u32 Read = 0;
        SEvent Answered = {};

        void NotePosted(bool posted);
        void NoteLeft(bool posted);
        bool PostDrop(Sink events, Physical::Point point, DropPayload* payload);
        void Answer(u32 acceptedKinds, u32 eventsRead);
        u32 AwaitKinds(u64 patienceUs = 40000);
        u32 Kinds() const;
    };
}
