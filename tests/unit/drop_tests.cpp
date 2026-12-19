#include "tests/unit/support.h"
#include "loopui/ui/input/drop.h"
#include "loopui/platform/input/drop_internal.h"
#include "loopui/runtime/event_queue_internal.h"
#if S_PLATFORM_WINDOWS
#include "loopui/win32.h"
#include <shlobj.h>
#include "loopui/platform/windowing/win32/win32_windowing_internal.h"
#endif

namespace UnitTests
{
    namespace Queue = EventQueue;
    namespace Drop = Input::Internal::Drop;

    static u32 MakeHtmlClip(char* out, u32 capacity, const char* sourceUrl, const char* before, const char* fragment, const char* after)
    {
        static constexpr char format[] =
            "Version:0.9\r\nStartHTML:%010u\r\nEndHTML:%010u\r\nStartFragment:%010u\r\nEndFragment:%010u\r\n%s%s%s";
        char source[256] = {};
        if (sourceUrl) snprintf(source, sizeof(source), "SourceURL:%s\r\n", sourceUrl);
        const u32 header = (u32)snprintf(nullptr, 0, format, 0u, 0u, 0u, 0u, source, "", "");
        const u32 start = header + (u32)strlen(before);
        const u32 end = start + (u32)strlen(fragment);
        const u32 total = end + (u32)strlen(after);
        snprintf(out, capacity, format, header, total, start, end, source, "", "");
        snprintf(out + header, capacity - header, "%s%s%s", before, fragment, after);
        return total;
    }

    static bool SameText(const char* data, u32 start, u32 end, const char* expected)
    {
        return end - start == strlen(expected) && !memcmp(data + start, expected, end - start);
    }

    void Drop_HtmlClipboard_ValidatesFragmentOffsets()
    {
        char clip[1024];
        Drop::HtmlClip parsed;
        u32 size = MakeHtmlClip(clip, sizeof(clip), "https://example.com/page", "<html><body><!--StartFragment-->",
            "<img src=\"https://example.com/cat.png\">", "<!--EndFragment--></body></html>");
        Expect(Drop::ParseHtmlClip(clip, size, &parsed), "an HTML clip parses");
        Expect(SameText(clip, parsed.FragmentStart, parsed.FragmentEnd, "<img src=\"https://example.com/cat.png\">"), "the clip's fragment is its offsets'");
        Expect(SameText(clip, parsed.SourceUrlStart, parsed.SourceUrlEnd, "https://example.com/page"), "the clip's SourceURL is read");

        size = MakeHtmlClip(clip, sizeof(clip), nullptr, "<html><body>", "<b>bold</b>", "</body></html>");
        clip[size] = 0;
        Expect(Drop::ParseHtmlClip(clip, size + 1, &parsed) && SameText(clip, parsed.FragmentStart, parsed.FragmentEnd, "<b>bold</b>"),
            "a clip without a SourceURL keeps its fragment");
        Expect(parsed.SourceUrlStart == parsed.SourceUrlEnd, "a missing SourceURL is empty");

        const char* markers = "Version:0.9\r\nStartHTML:-1\r\nEndHTML:-1\r\n<html><!--StartFragment-->hi<!--EndFragment--></html>";
        Expect(Drop::ParseHtmlClip(markers, (u32)strlen(markers), &parsed) && SameText(markers, parsed.FragmentStart, parsed.FragmentEnd, "hi"),
            "without offsets the comments mark the fragment");

        const char* broken = "Version:0.9\r\nStartFragment:0000009999\r\nEndFragment:0000009999\r\n<html>no markers</html>";
        Expect(!Drop::ParseHtmlClip(broken, (u32)strlen(broken), &parsed), "offsets past the end and no markers fail");
        Expect(!Drop::ParseHtmlClip("plain text", 10, &parsed), "text with no header fails");
    }

    static void PutLittle32(byte* at, u32 value)
    {
        for (u32 i = 0; i < 4; ++i) at[i] = (byte)(value >> (8 * i));
    }

    static void PutDibHeader(byte* dib, u32 headerSize, i32 width, i32 height, u16 bitCount, u32 compression)
    {
        memset(dib, 0, headerSize);
        PutLittle32(dib, headerSize);
        PutLittle32(dib + 4, (u32)width);
        PutLittle32(dib + 8, (u32)height);
        dib[12] = 1;
        dib[14] = (byte)bitCount;
        PutLittle32(dib + 16, compression);
    }

    void Drop_DibConversion_DecodesRowsAndScalesChannelMasks()
    {
        SArena* arena = SArena_Create({ .Name = "drop bitmaps" });
        u32 width = 0, height = 0;
        byte* pixels = nullptr;

        byte rgb[40 + 8 * 2] = {};
        PutDibHeader(rgb, 40, 2, 2, 24, 0);
        const byte rows[16] = { 1, 2, 3, 4, 5, 6, 0, 0, 7, 8, 9, 10, 11, 12, 0, 0 };
        memcpy(rgb + 40, rows, sizeof(rows));
        Expect(Drop::DecodeDib(arena, rgb, sizeof(rgb), &width, &height, &pixels) && width == 2 && height == 2, "a 24 bit DIB decodes");
        const byte expected[16] = { 7, 8, 9, 255, 10, 11, 12, 255, 1, 2, 3, 255, 4, 5, 6, 255 };
        Expect(pixels && !memcmp(pixels, expected, sizeof(expected)), "a bottom-up DIB comes out top-down, opaque, in BGRA");

        byte plain[40 + 4] = {};
        PutDibHeader(plain, 40, 1, -1, 32, 0);
        PutLittle32(plain + 40, 0x00112233);
        Expect(Drop::DecodeDib(arena, plain, sizeof(plain), &width, &height, &pixels) && pixels[0] == 0x33 && pixels[2] == 0x11 && pixels[3] == 255,
            "a 32 bit DIB whose alpha is all zero is opaque");

        byte fields[124 + 4] = {};
        PutDibHeader(fields, 124, 1, 1, 32, 3);
        PutLittle32(fields + 40, 0x00FF0000);
        PutLittle32(fields + 44, 0x0000FF00);
        PutLittle32(fields + 48, 0x000000FF);
        PutLittle32(fields + 52, 0xFF000000);
        PutLittle32(fields + 124, 0x80405060);
        Expect(Drop::DecodeDib(arena, fields, sizeof(fields), &width, &height, &pixels) && pixels[0] == 0x60 && pixels[1] == 0x50
                && pixels[2] == 0x40 && pixels[3] == 0x80,
            "a V5 DIB's masks place each channel and keep alpha");

        byte swapped[40 + 12 + 4] = {};
        PutDibHeader(swapped, 40, 1, 1, 32, 3);
        PutLittle32(swapped + 40, 0x000000FF);
        PutLittle32(swapped + 44, 0x0000FF00);
        PutLittle32(swapped + 48, 0x00FF0000);
        PutLittle32(swapped + 52, 0x00AABBCC);
        Expect(Drop::DecodeDib(arena, swapped, sizeof(swapped), &width, &height, &pixels) && pixels[0] == 0xAA && pixels[2] == 0xCC,
            "an info header's masks follow it");

        Expect(!Drop::DecodeDib(arena, rgb, 50, &width, &height, &pixels), "a DIB cut short fails");
        PutDibHeader(plain, 40, 1, 1, 8, 0);
        Expect(!Drop::DecodeDib(arena, plain, sizeof(plain), &width, &height, &pixels), "a palette DIB is not read");

        PutDibHeader(plain, 40, 1, 1, 32, 0);
        PutLittle32(plain + 32, 0x40000000u);
        Expect(!Drop::DecodeDib(arena, plain, sizeof(plain), &width, &height, &pixels), "a wrapping colorsUsed fails");
        byte badHeader[64] = {};
        PutDibHeader(badHeader, 44, 1, 1, 32, 3);
        Expect(!Drop::DecodeDib(arena, badHeader, sizeof(badHeader), &width, &height, &pixels), "a bitfield header too small for masks fails");

        byte wideMask[40 + 12 + 4] = {};
        PutDibHeader(wideMask, 40, 1, 1, 32, 3);
        PutLittle32(wideMask + 40, 0xFFFFFFFFu);
        PutLittle32(wideMask + 44, 0u);
        PutLittle32(wideMask + 48, 0u);
        PutLittle32(wideMask + 52, 0xFFFFFFFFu);
        Expect(Drop::DecodeDib(arena, wideMask, sizeof(wideMask), &width, &height, &pixels) && pixels[2] == 255,
            "a 32 bit channel mask scales without overflow");
        SArena_Release(arena);
    }

    void Drop_NativeFeedback_RejectsEmptyAndUnqueuedPayloads()
    {
        Drop::Feedback feedback;
        auto* queue = Queue::Create(g_arena);
        const auto events = Queue::Sink(queue);
        Expect(!feedback.PostDrop(events, {}, Drop::Create()), "an unreadable drop ends the drag without claiming success");
        auto* payload = Drop::Create();
        Drop::SetText(payload, S("ok"), 2);
        Expect(feedback.PostDrop(events, {}, payload), "a queued payload reports success");
        Queue::Destroy(queue);

        const Input::Sink rejecting = { .Post = [](void*, const Input::Event& event, bool)
        {
            Drop::Release(event.DropPayload);
            return false;
        } };
        payload = Drop::Create();
        Drop::SetText(payload, S("no"), 2);
        Expect(!feedback.PostDrop(rejecting, {}, payload) && feedback.Posted == 2, "a rejected drop neither succeeds nor waits for feedback");
    }

    void Drop_MixedPayload_EnforcesLimitsAndReleasesQueuedData()
    {
        SArena* arena = SArena_Create({ .Name = "drop payloads" });
        const SChar* source = Input::FindHtmlImageSource(arena, S("<p>An <IMG alt=\"cat\" SRC='https://a.com/c.png?w=1&amp;h=2'></p>"));
        Expect(source && !SStr_Compare(source, S("https://a.com/c.png?w=1&h=2")), "an img's src is found and its references decoded");
        source = Input::FindHtmlImageSource(arena, S("<imgx src=a.png><img data-src=b.png src = c.png>"));
        Expect(source && !SStr_Compare(source, S("c.png")), "only an img's own src counts");
        Expect(!Input::FindHtmlImageSource(arena, S("<a href=x.png>no image</a>")), "HTML with no img has no source");

        const byte png[24] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n', 0, 0, 0, 13, 'I', 'H', 'D', 'R', 0, 0, 1, 0, 0, 0, 0, 64 };
        u32 width = 0, height = 0;
        Expect(Drop::ReadPngSize(png, sizeof(png), &width, &height) && width == 256 && height == 64, "a PNG's size comes from its header");

        const u32 live = SArena_LiveCount();
        Input::DropPayload* payload = Drop::Create();
        Expect(Drop::SetImagePng(payload, png, sizeof(png)) && payload->Image.Width == 256, "a payload takes a PNG");
        Input::DropPayload* other = Drop::Create();
        Expect(!Drop::SetImagePng(other, (const byte*)"GIF89a not a png at all.", 24) && !other->Kinds, "a payload refuses what isn't a PNG");
        Drop::Release(other);
        for (u32 i = 0; i <= Input::MaxDropFiles; ++i) Drop::AddFile(payload, S("C:/f.png"), 8);
        Expect(payload->FileCount == Input::MaxDropFiles && payload->Truncated, "files past the cap are left out");
        Drop::AddUrl(payload, S("https://a.com"), 13);
        Drop::AddUrl(payload, S("https://a.com"), 13);
        Expect(payload->UrlCount == 1, "a URL offered twice is kept once");
        byte* bytes = nullptr;
        Expect(!Drop::AddVirtualFile(payload, S("huge.bin"), 8, Input::MaxDropBytes, &bytes) && !bytes, "a file past the byte cap is left out");
        Expect(!Drop::AddVirtualFile(payload, S("wrap.bin"), 8, UINT64_MAX, &bytes) && !bytes, "a huge virtual file size does not wrap");
        Expect(Drop::AddVirtualFile(payload, S("small.txt"), 9, 3, &bytes) && bytes, "a small virtual file has room");
        const Input::DropSummary summary = Drop::Summarize(payload);
        Expect(summary.Has(Input::DropKind::Files) && summary.Has(Input::DropKind::VirtualFiles) && summary.Has(Input::DropKind::Image)
                && summary.FileCount == Input::MaxDropFiles && summary.VirtualFileCount == 1,
            "a summary counts what the payload holds");

        Queue::Queue* queue = Queue::Create(arena);
        Queue::Sink(queue).Drop(1, 2, payload);
        Queue::Destroy(queue);
        Expect(SArena_LiveCount() == live, "a queue releases the drops left in it");
        SArena_Release(arena);
    }

#if S_PLATFORM_WINDOWS
    static void SetData(IDataObject* data, const wchar_t* formatName, CLIPFORMAT format, const void* bytes, size_t size, LONG index = -1)
    {
        if (formatName) format = (CLIPFORMAT)::RegisterClipboardFormatW(formatName);
        HGLOBAL memory = ::GlobalAlloc(GMEM_MOVEABLE, size);
        memcpy(::GlobalLock(memory), bytes, size);
        ::GlobalUnlock(memory);
        FORMATETC query = { format, nullptr, DVASPECT_CONTENT, index, TYMED_HGLOBAL };
        STGMEDIUM medium = {};
        medium.tymed = TYMED_HGLOBAL;
        medium.hGlobal = memory;
        if (data->SetData(&query, &medium, TRUE) != S_OK) ::GlobalFree(memory);
    }

    static void SetStream(IDataObject* data, const wchar_t* formatName, const void* bytes, u32 size, LONG index = -1)
    {
        FORMATETC query = { (CLIPFORMAT)::RegisterClipboardFormatW(formatName), nullptr, DVASPECT_CONTENT, index, TYMED_ISTREAM };
        STGMEDIUM medium = {};
        medium.tymed = TYMED_ISTREAM;
        HGLOBAL memory = ::GlobalAlloc(GMEM_MOVEABLE, size);
        memcpy(::GlobalLock(memory), bytes, size);
        ::GlobalUnlock(memory);
        ::CreateStreamOnHGlobal(memory, TRUE, &medium.pstm);
        if (data->SetData(&query, &medium, TRUE) != S_OK) medium.pstm->Release();
    }

    static void SetVirtualFile(IDataObject* data, const wchar_t* name, u64 size)
    {
        FILEGROUPDESCRIPTORW group = {};
        group.cItems = 1;
        group.fgd[0].dwFlags = FD_FILESIZE;
        group.fgd[0].nFileSizeHigh = (DWORD)(size >> 32);
        group.fgd[0].nFileSizeLow = (DWORD)size;
        wcscpy_s(group.fgd[0].cFileName, name);
        SetData(data, CFSTR_FILEDESCRIPTORW, 0, &group, sizeof(group));
    }

    void Drop_WindowsDataObjects_ExtractFilesImagesAndVirtualStreams()
    {
        const HRESULT ole = ::OleInitialize(nullptr);
        const u32 live = SArena_LiveCount();

        IDataObject* data = nullptr;
        ::SHCreateDataObject(nullptr, 0, nullptr, nullptr, IID_PPV_ARGS(&data));
        const wchar_t c_paths[] = L"C:\\photos\\cat.png\0D:\\dog.jpg\0";
        byte drop[sizeof(DROPFILES) + sizeof(c_paths) + sizeof(wchar_t)] = {};
        ((DROPFILES*)drop)->pFiles = sizeof(DROPFILES);
        ((DROPFILES*)drop)->fWide = TRUE;
        memcpy(drop + sizeof(DROPFILES), c_paths, sizeof(c_paths));
        SetData(data, nullptr, CF_HDROP, drop, sizeof(drop));
        SetData(data, CFSTR_INETURLW, 0, L"https://example.com/cat.png\r\n", 30 * sizeof(wchar_t));
        SetData(data, nullptr, CF_UNICODETEXT, L"dragged text", 13 * sizeof(wchar_t));
        char clip[512];
        const u32 clipSize = MakeHtmlClip(clip, sizeof(clip), "https://example.com/", "<html><body><!--StartFragment-->",
            "<img src=\"https://example.com/caf\xC3\xA9.png\">", "<!--EndFragment--></body></html>");
        SetData(data, L"HTML Format", 0, clip, clipSize);
        byte dib[40 + 4] = {};
        PutDibHeader(dib, 40, 1, 1, 32, 0);
        PutLittle32(dib + 40, 0x00102030);
        SetData(data, nullptr, CF_DIB, dib, sizeof(dib));

        const Input::DropSummary summary = Windowing::Internal::SummarizeDropData(data);
        Expect(summary.FileCount == 2 && summary.Has(Input::DropKind::Urls) && summary.Has(Input::DropKind::Text) && summary.Has(Input::DropKind::Html)
                && summary.Has(Input::DropKind::Image) && !summary.Has(Input::DropKind::VirtualFiles),
            "a drag's summary names what it offers");
        Input::DropPayload* payload = Windowing::Internal::ReadDropData(data);
        Expect(payload->FileCount == 2 && !SStr_Compare(payload->Files[0], S("C:\\photos\\cat.png")) && !SStr_Compare(payload->Files[1], S("D:\\dog.jpg")),
            "a file manager's paths are read");
        Expect(payload->UrlCount == 1 && !SStr_Compare(payload->Urls[0], S("https://example.com/cat.png")), "a link is read, without its line break");
        Expect(payload->Text && !SStr_Compare(payload->Text, S("dragged text")), "text is read");
        Expect(payload->Html && !SStr_Compare(payload->Html, S("<img src=\"https://example.com/caf\u00e9.png\">"))
                && payload->HtmlSourceUrl && !SStr_Compare(payload->HtmlSourceUrl, S("https://example.com/")),
            "HTML's fragment and source are read from UTF-8");
        u32 width = 0, height = 0;
        Expect(payload->Has(Input::DropKind::Image) && Drop::ReadPngSize(payload->Image.Png, payload->Image.PngSize, &width, &height) && width == 1
                && height == 1,
            "a bitmap is encoded as PNG");
        Drop::Release(payload);

        payload = Windowing::Internal::ReadDropData(data, Input::DropKind::Files);
        Expect(payload->Kinds == Input::DropKind::Files && payload->FileCount == 2 && !payload->Text && !payload->Html && !payload->Image.Png,
            "wantedKinds reads only the kinds the target accepts");
        Drop::Release(payload);
        data->Release();

        struct FailingStream final : IStream
        {
            ULONG Refs = 1;
            HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override
            {
                if (!out) return E_POINTER;
                if (id == __uuidof(IUnknown) || id == __uuidof(ISequentialStream) || id == __uuidof(IStream))
                {
                    *out = static_cast<IStream*>(this);
                    AddRef();
                    return S_OK;
                }
                *out = nullptr;
                return E_NOINTERFACE;
            }
            ULONG STDMETHODCALLTYPE AddRef() override { return ++Refs; }
            ULONG STDMETHODCALLTYPE Release() override
            {
                const ULONG r = --Refs;
                if (!r) delete this;
                return r;
            }
            HRESULT STDMETHODCALLTYPE Read(void*, ULONG, ULONG* read) override
            {
                if (read) *read = 0;
                return E_FAIL;
            }
            HRESULT STDMETHODCALLTYPE Write(const void*, ULONG, ULONG*) override { return E_NOTIMPL; }
            HRESULT STDMETHODCALLTYPE Seek(LARGE_INTEGER, DWORD, ULARGE_INTEGER*) override { return S_OK; }
            HRESULT STDMETHODCALLTYPE SetSize(ULARGE_INTEGER) override { return E_NOTIMPL; }
            HRESULT STDMETHODCALLTYPE CopyTo(IStream*, ULARGE_INTEGER, ULARGE_INTEGER*, ULARGE_INTEGER*) override { return E_NOTIMPL; }
            HRESULT STDMETHODCALLTYPE Commit(DWORD) override { return E_NOTIMPL; }
            HRESULT STDMETHODCALLTYPE Revert() override { return E_NOTIMPL; }
            HRESULT STDMETHODCALLTYPE LockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return E_NOTIMPL; }
            HRESULT STDMETHODCALLTYPE UnlockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return E_NOTIMPL; }
            HRESULT STDMETHODCALLTYPE Stat(STATSTG*, DWORD) override { return E_NOTIMPL; }
            HRESULT STDMETHODCALLTYPE Clone(IStream**) override { return E_NOTIMPL; }
        };
        ::SHCreateDataObject(nullptr, 0, nullptr, nullptr, IID_PPV_ARGS(&data));
        SetVirtualFile(data, L"broken.bin", 16);
        {
            FORMATETC query = { (CLIPFORMAT)::RegisterClipboardFormatW(CFSTR_FILECONTENTS), nullptr, DVASPECT_CONTENT, 0, TYMED_ISTREAM };
            STGMEDIUM medium = {};
            medium.tymed = TYMED_ISTREAM;
            medium.pstm = new FailingStream();
            if (data->SetData(&query, &medium, TRUE) != S_OK) medium.pstm->Release();
        }
        payload = Windowing::Internal::ReadDropData(data);
        Expect(payload->VirtualFileCount == 0 && !payload->Has(Input::DropKind::VirtualFiles), "a failing virtual file stream is skipped");
        Drop::Release(payload);
        data->Release();

        ::SHCreateDataObject(nullptr, 0, nullptr, nullptr, IID_PPV_ARGS(&data));
        SetVirtualFile(data, L"huge.iso", 1ull << 32);
        payload = Windowing::Internal::ReadDropData(data);
        Expect(payload->VirtualFileCount == 0 && payload->Truncated, "an oversized FD_FILESIZE is skipped and marks Truncated");
        Drop::Release(payload);
        data->Release();

        ::SHCreateDataObject(nullptr, 0, nullptr, nullptr, IID_PPV_ARGS(&data));
        const byte c_contents[] = { 'G', 'I', 'F', '8', '9', 'a', 1, 2, 3 };
        SetVirtualFile(data, L"cat.gif", sizeof(c_contents));
        SetStream(data, CFSTR_FILECONTENTS, c_contents, sizeof(c_contents), 0);
        const byte png[24] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n', 0, 0, 0, 13, 'I', 'H', 'D', 'R', 0, 0, 0, 7, 0, 0, 0, 9 };
        SetStream(data, L"PNG", png, sizeof(png));
        SetData(data, L"text/x-moz-url", 0, L"https://example.com/cat.gif\nA cat", 34 * sizeof(wchar_t));
        payload = Windowing::Internal::ReadDropData(data);
        Expect(payload->VirtualFileCount == 1 && !SStr_Compare(payload->VirtualFiles[0].Name, S("cat.gif"))
                && payload->VirtualFiles[0].Size == sizeof(c_contents) && !memcmp(payload->VirtualFiles[0].Bytes, c_contents, sizeof(c_contents)),
            "a virtual file's name and streamed bytes are read");
        Expect(payload->Image.Width == 7 && payload->Image.Height == 9, "a PNG offered as such is kept as it is");
        Expect(payload->UrlCount == 1 && !SStr_Compare(payload->Urls[0], S("https://example.com/cat.gif")), "Firefox's URL is its first line");
        Drop::Release(payload);
        data->Release();

        Expect(SArena_LiveCount() == live, "reading a drag leaves no memory behind");
        if (SUCCEEDED(ole)) ::OleUninitialize();
    }
#endif
}
