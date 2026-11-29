#pragma once
#include "loopui/core/types/synchronization.h"
#include "loopui/platform/input/drop.h"

struct SArena;

// Building a drop's payload, for the backends that read another app's drag and for hosts that
// make one up. A payload owns an arena of its own: one thread fills it, posts it with
// Runtime::EventQueue::PostDrop, and the context's thread reads and releases it.
namespace Input::Internal::Drop
{
    DropPayload* Create();
    void Release(DropPayload* payload);

    DropSummary Summarize(const DropPayload* payload);

    // Each copies what it is given and returns false when a cap leaves it out, marking the payload
    // truncated. Lengths are in code units and exclude any terminator.
    bool AddFile(DropPayload* payload, const SChar* path, u32 length);
    bool AddUrl(DropPayload* payload, const SChar* url, u32 length);
    bool SetText(DropPayload* payload, const SChar* text, u32 length);
    bool SetHtml(DropPayload* payload, const SChar* html, u32 length, const SChar* sourceUrl, u32 sourceUrlLength);
    // A virtual file of size bytes, which the caller fills through outBytes (null for an empty file).
    bool AddVirtualFile(DropPayload* payload, const SChar* name, u32 nameLength, u64 size, u8** outBytes);
    // PNG bytes, whose size is read from their header; false when they aren't a PNG.
    bool SetImagePng(DropPayload* payload, const u8* png, u32 size);

    bool ReadPngSize(const u8* png, u32 size, u32* outWidth, u32* outHeight);

    // Windows's "HTML Format": a header of byte offsets, then UTF-8 HTML. The fragment that was
    // copied and the SourceURL, as byte ranges of the data; a missing SourceURL is an empty range.
    struct HtmlClip
    {
        u32 FragmentStart = 0;
        u32 FragmentEnd = 0;
        u32 SourceUrlStart = 0;
        u32 SourceUrlEnd = 0;
    };
    bool ParseHtmlClip(const char* data, u32 size, HtmlClip* outClip);

    // A device-independent bitmap (CF_DIB or CF_DIBV5: its header, masks, palette and rows) as
    // top-down, straight-alpha BGRA rows of 4 * width bytes in the arena. Uncompressed 24 and 32 bit
    // and bit fields; a 32 bit image whose alpha is all zero is opaque, as such images are drawn.
    bool DecodeDib(SArena* arena, const u8* dib, u32 size, u32* outWidth, u32* outHeight, u8** outPixels);

    // Syncs the window thread's OS drag callbacks with the render thread's per-frame answer.
    // The window thread posts events and waits briefly for the UI's latest answer (the DropKind
    // mask accepted by the element under the drag, or 0 when refused).
    struct Feedback
    {
        u32 AcceptedKinds = 0;
        u32 Posted = 0;
        u32 Read = 0;
        SEvent Answered = {};

        void NotePosted(bool posted);
        void NoteLeft(bool posted);
        void Answer(u32 acceptedKinds, u32 eventsRead);
        u32 AwaitKinds(u64 patienceUs = 40000);
        u32 Kinds() const;
    };
}
