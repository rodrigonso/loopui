#include "loopui/pch_platform.h"

#include <ole2.h>
#include <shlobj.h>
#include <shellapi.h>

#include "loopui/platform/image/image.h"
#include "loopui/platform/input/drop_internal.h"
#include "loopui/platform/windowing/win32/win32_windowing_internal.h"
#include "loopui/platform/windowing/windowing.h"
#include "loopui/runtime/event_queue.h"

// Drops from other apps. OLE calls the drop target on the window's thread, while the UI runs on
// the render thread: what a drag offers and what it drops are read here and posted to the queue,
// and whether to show a drop is the UI's answer for its last frame, waited for a moment so that
// it is the answer for where the drag is now.
namespace
{
    namespace Drop = Input::Internal::Drop;

    struct Formats
    {
        CLIPFORMAT FileDescriptor = 0;
        CLIPFORMAT FileContents = 0;
        CLIPFORMAT Url = 0;
        CLIPFORMAT MozUrl = 0;
        CLIPFORMAT Html = 0;
        CLIPFORMAT Png = 0;
    };

    Formats g_formats = {};
    Drop::Feedback g_feedback = {};

    void RegisterFormats()
    {
        if (g_formats.FileDescriptor) return;
        g_formats.FileDescriptor = (CLIPFORMAT)::RegisterClipboardFormatW(CFSTR_FILEDESCRIPTORW);
        g_formats.FileContents = (CLIPFORMAT)::RegisterClipboardFormatW(CFSTR_FILECONTENTS);
        g_formats.Url = (CLIPFORMAT)::RegisterClipboardFormatW(CFSTR_INETURLW);
        g_formats.MozUrl = (CLIPFORMAT)::RegisterClipboardFormatW(ToWide(S("text/x-moz-url")));
        g_formats.Html = (CLIPFORMAT)::RegisterClipboardFormatW(ToWide(S("HTML Format")));
        g_formats.Png = (CLIPFORMAT)::RegisterClipboardFormatW(ToWide(S("PNG")));
    }

    FORMATETC Format(CLIPFORMAT format, DWORD media, LONG index = -1) { return { format, nullptr, DVASPECT_CONTENT, index, media }; }

    bool Offers(IDataObject* data, CLIPFORMAT format)
    {
        FORMATETC query = Format(format, TYMED_HGLOBAL | TYMED_ISTREAM);
        return format && data->QueryGetData(&query) == S_OK;
    }

    // One format's data, released with it.
    struct Medium
    {
        STGMEDIUM Storage = {};
        const byte* Bytes = nullptr;
        SIZE_T Size = 0;

        Medium() = default;
        Medium(const Medium&) = delete;
        Medium& operator=(const Medium&) = delete;

        bool Get(IDataObject* data, CLIPFORMAT format, DWORD media, LONG index = -1)
        {
            FORMATETC query = Format(format, media, index);
            if (!format || data->GetData(&query, &Storage) != S_OK) return false;
            if (Storage.tymed != TYMED_HGLOBAL) return Storage.tymed == TYMED_ISTREAM && Storage.pstm;
            Bytes = (const byte*)::GlobalLock(Storage.hGlobal);
            Size = Bytes ? ::GlobalSize(Storage.hGlobal) : 0;
            return Bytes != nullptr;
        }

        // UTF-16 text, up to its terminator or its end.
        u32 TextLength() const
        {
            const SChar* text = (const SChar*)Bytes;
            const SIZE_T units = Size / sizeof(SChar);
            u32 length = 0;
            while (length < units && length < UINT32_MAX && text[length]) ++length;
            return length;
        }

        ~Medium()
        {
            if (Bytes) ::GlobalUnlock(Storage.hGlobal);
            if (Storage.tymed != TYMED_NULL) ::ReleaseStgMedium(&Storage);
        }
    };

    // A stream's bytes, to its end or one past the payload's cap, contiguous in an empty arena.
    // Returns false and leaves *outBytes null when reading fails.
    bool ReadStream(IStream* stream, SArena* arena, const byte** outBytes, u64* outSize)
    {
        LARGE_INTEGER start = {};
        stream->Seek(start, STREAM_SEEK_SET, nullptr);
        *outBytes = nullptr;
        *outSize = 0;
        u64 total = 0;
        while (total <= Input::MaxDropBytes)
        {
            const SArenaTail tail = SArena_BeginWrite(arena, 64 * 1024);
            if (!*outBytes) *outBytes = tail.Data;
            ULONG read = 0;
            const size_t chunk = tail.Available < ((size_t)1 << 20) ? tail.Available : ((size_t)1 << 20);
            const HRESULT hr = stream->Read(tail.Data, (ULONG)chunk, &read);
            if (FAILED(hr) || read > chunk)
            {
                SArena_EndWrite(arena, 0);
                *outBytes = nullptr;
                return false;
            }
            SArena_EndWrite(arena, read);
            total += read;
            if (read == 0) break;
        }
        *outSize = total;
        return true;
    }

    // A format's bytes, whether it comes in memory or as a stream, up to one past the payload's cap;
    // null when it isn't offered.
    const byte* ReadBytes(IDataObject* data, CLIPFORMAT format, LONG index, SArena* arena, u64* outSize)
    {
        *outSize = 0;
        Medium medium;
        if (!medium.Get(data, format, TYMED_HGLOBAL | TYMED_ISTREAM, index)) return nullptr;
        if (medium.Storage.tymed == TYMED_ISTREAM)
        {
            const byte* bytes = nullptr;
            return ReadStream(medium.Storage.pstm, arena, &bytes, outSize) ? bytes : nullptr;
        }
        const SIZE_T size = medium.Size <= Input::MaxDropBytes ? medium.Size : (SIZE_T)Input::MaxDropBytes + 1;
        byte* copy = SArena_PushArrayNoZero<byte>(arena, size ? size : 1);
        memcpy(copy, medium.Bytes, size);
        *outSize = size;
        return copy;
    }

    u32 CountVirtualFiles(const Medium& group)
    {
        if (group.Size < offsetof(FILEGROUPDESCRIPTORW, fgd)) return 0;
        const auto* descriptor = (const FILEGROUPDESCRIPTORW*)group.Bytes;
        const SIZE_T room = (group.Size - offsetof(FILEGROUPDESCRIPTORW, fgd)) / sizeof(FILEDESCRIPTORW);
        return (u32)(descriptor->cItems < room ? descriptor->cItems : room);
    }

    bool IsDirectory(const FILEDESCRIPTORW& file)
    {
        return (file.dwFlags & FD_ATTRIBUTES) && (file.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY);
    }

    Input::DropSummary Summarize(IDataObject* data)
    {
        Input::DropSummary summary = {};
        if (Medium files; files.Get(data, CF_HDROP, TYMED_HGLOBAL))
        {
            summary.FileCount = ::DragQueryFileW((HDROP)files.Storage.hGlobal, 0xFFFFFFFF, nullptr, 0);
            if (summary.FileCount) summary.Kinds |= Input::DropKind::Files;
        }
        if (Medium group; group.Get(data, g_formats.FileDescriptor, TYMED_HGLOBAL))
        {
            const auto* descriptor = (const FILEGROUPDESCRIPTORW*)group.Bytes;
            const u32 count = CountVirtualFiles(group);
            for (u32 i = 0; i < count; ++i) summary.VirtualFileCount += IsDirectory(descriptor->fgd[i]) ? 0 : 1;
            if (summary.VirtualFileCount) summary.Kinds |= Input::DropKind::VirtualFiles;
        }
        if (Offers(data, g_formats.Url) || Offers(data, g_formats.MozUrl)) summary.Kinds |= Input::DropKind::Urls;
        if (Offers(data, CF_UNICODETEXT)) summary.Kinds |= Input::DropKind::Text;
        if (Offers(data, g_formats.Html)) summary.Kinds |= Input::DropKind::Html;
        if (Offers(data, g_formats.Png) || Offers(data, CF_DIBV5) || Offers(data, CF_DIB)) summary.Kinds |= Input::DropKind::Image;
        return summary;
    }

    void ReadFiles(IDataObject* data, Input::DropPayload* payload, SArena* scratch)
    {
        Medium files;
        if (!files.Get(data, CF_HDROP, TYMED_HGLOBAL)) return;
        const HDROP drop = (HDROP)files.Storage.hGlobal;
        const u32 count = ::DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
        for (u32 i = 0; i < count && !payload->Truncated; ++i)
        {
            SArenaScope scope(scratch);
            const u32 length = ::DragQueryFileW(drop, i, nullptr, 0);
            SChar* path = SArena_PushArrayNoZero<SChar>(scratch, (size_t)length + 1);
            if (::DragQueryFileW(drop, i, ToWide(path), length + 1) == length) Drop::AddFile(payload, path, length);
        }
    }

    // Files with no path, as a browser offers a dragged image: a descriptor of names and sizes, and
    // each one's contents by its index.
    void ReadVirtualFiles(IDataObject* data, Input::DropPayload* payload, SArena* scratch)
    {
        Medium group;
        if (!group.Get(data, g_formats.FileDescriptor, TYMED_HGLOBAL)) return;
        const auto* descriptor = (const FILEGROUPDESCRIPTORW*)group.Bytes;
        const u32 count = CountVirtualFiles(group);
        for (u32 i = 0; i < count && !payload->Truncated; ++i)
        {
            const FILEDESCRIPTORW& file = descriptor->fgd[i];
            if (IsDirectory(file)) continue;
            const u64 declared = ((u64)file.nFileSizeHigh << 32) | file.nFileSizeLow;
            if ((file.dwFlags & FD_FILESIZE) && declared > Input::MaxDropBytes)
            {
                payload->Truncated = true;
                continue;
            }
            u32 nameLength = 0;
            while (nameLength < MAX_PATH && file.cFileName[nameLength]) ++nameLength;

            SArena_Reset(scratch);
            u64 size = 0;
            const byte* bytes = ReadBytes(data, g_formats.FileContents, (LONG)i, scratch, &size);
            if (!bytes) continue;
            // Memory is often rounded up past the file; the descriptor knows its size.
            if ((file.dwFlags & FD_FILESIZE) && declared < size) size = declared;
            byte* into = nullptr;
            if (Drop::AddVirtualFile(payload, (const SChar*)file.cFileName, nameLength, size, &into) && size) memcpy(into, bytes, (size_t)size);
        }
        SArena_Reset(scratch);
    }

    void ReadUrls(IDataObject* data, Input::DropPayload* payload)
    {
        if (Medium url; url.Get(data, g_formats.Url, TYMED_HGLOBAL))
        {
            u32 length = url.TextLength();
            const SChar* text = (const SChar*)url.Bytes;
            while (length && SChar_IsSpaceAscii(text[length - 1])) --length;
            Drop::AddUrl(payload, text, length);
        }
        // Firefox's: the URL, a newline, then the link's title.
        if (Medium moz; moz.Get(data, g_formats.MozUrl, TYMED_HGLOBAL))
        {
            const SChar* text = (const SChar*)moz.Bytes;
            const u32 length = moz.TextLength();
            u32 end = 0;
            while (end < length && text[end] != u'\r' && text[end] != u'\n') ++end;
            Drop::AddUrl(payload, text, end);
        }
    }

    void ReadText(IDataObject* data, Input::DropPayload* payload)
    {
        Medium text;
        if (text.Get(data, CF_UNICODETEXT, TYMED_HGLOBAL)) Drop::SetText(payload, (const SChar*)text.Bytes, text.TextLength());
    }

    void ReadHtml(IDataObject* data, Input::DropPayload* payload, SArena* scratch)
    {
        Medium html;
        if (!html.Get(data, g_formats.Html, TYMED_HGLOBAL) || html.Size > Input::MaxDropBytes) return;
        const char* bytes = (const char*)html.Bytes;
        Drop::HtmlClip clip;
        if (!Drop::ParseHtmlClip(bytes, (u32)html.Size, &clip)) return;
        SArenaScope scope(scratch);
        auto utf16 = [&](u32 start, u32 end, u32* outLength)
        {
            const u32 length = SStr_FromUtf8(bytes + start, end - start, nullptr, 0);
            SChar* text = SArena_PushArrayNoZero<SChar>(scratch, (size_t)length + 1);
            SStr_FromUtf8(bytes + start, end - start, text, length);
            *outLength = length;
            return text;
        };
        u32 fragmentLength = 0, sourceLength = 0;
        const SChar* fragment = utf16(clip.FragmentStart, clip.FragmentEnd, &fragmentLength);
        const SChar* source = utf16(clip.SourceUrlStart, clip.SourceUrlEnd, &sourceLength);
        Drop::SetHtml(payload, fragment, fragmentLength, source, sourceLength);
    }

    // PNG as it comes when it is offered, as browsers and image editors do; otherwise a bitmap,
    // encoded as PNG.
    void ReadImage(IDataObject* data, Input::DropPayload* payload, SArena* scratch)
    {
        SArena_Reset(scratch);
        u64 size = 0;
        const byte* png = ReadBytes(data, g_formats.Png, -1, scratch, &size);
        if (png && size <= UINT32_MAX && Drop::SetImagePng(payload, png, (u32)size)) return;
        for (CLIPFORMAT format : { (CLIPFORMAT)CF_DIBV5, (CLIPFORMAT)CF_DIB })
        {
            SArena_Reset(scratch);
            Medium bitmap;
            if (!bitmap.Get(data, format, TYMED_HGLOBAL) || bitmap.Size > UINT32_MAX) continue;
            u32 width = 0, height = 0;
            byte* pixels = nullptr;
            byte* encoded = nullptr;
            u32 encodedSize = 0;
            if (!Drop::DecodeDib(scratch, bitmap.Bytes, (u32)bitmap.Size, &width, &height, &pixels)) continue;
            if (!Image::EncodePng(scratch, width, height, width * 4, pixels, Image::PixelFormat::BGRA8Straight, &encoded, &encodedSize)) continue;
            if (Drop::SetImagePng(payload, encoded, encodedSize)) break;
        }
        SArena_Reset(scratch);
    }

    // Read while OLE holds the data, which lasts only for the call. Only reads kinds the target accepts.
    Input::DropPayload* ReadPayload(IDataObject* data, u32 wantedKinds)
    {
        Input::DropPayload* payload = Drop::Create();
        if (!wantedKinds) return payload;
        SArena* scratch = SArena_Create({ .Name = "drop data" });
        if (wantedKinds & Input::DropKind::Files) ReadFiles(data, payload, scratch);
        if (wantedKinds & Input::DropKind::VirtualFiles) ReadVirtualFiles(data, payload, scratch);
        if (wantedKinds & Input::DropKind::Urls) ReadUrls(data, payload);
        if (wantedKinds & Input::DropKind::Text) ReadText(data, payload);
        if (wantedKinds & Input::DropKind::Html) ReadHtml(data, payload, scratch);
        if (wantedKinds & Input::DropKind::Image) ReadImage(data, payload, scratch);
        SArena_Release(scratch);
        return payload;
    }

    // There is one, for the main window, in static storage: references don't own it.
    struct DropTarget final : IDropTarget
    {
        HWND Window = nullptr;
        Runtime::EventQueue::Queue* Events = nullptr;
        IDropTargetHelper* Helper = nullptr;
        DWORD Effect = DROPEFFECT_NONE;
        u32 AcceptedKinds = 0;
        Point32 Last = {};

        Point32 ClientPoint(POINTL screen) const
        {
            POINT point = { screen.x, screen.y };
            ::ScreenToClient(Window, &point);
            return { point.x, point.y };
        }

        // A copy, or a link where the source allows only that. Never a move: a file manager would
        // delete what it moved.
        static DWORD Choose(DWORD allowed, bool accepted)
        {
            if (!accepted) return DROPEFFECT_NONE;
            if (allowed & DROPEFFECT_COPY) return DROPEFFECT_COPY;
            if (allowed & DROPEFFECT_LINK) return DROPEFFECT_LINK;
            return DROPEFFECT_NONE;
        }

        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** object) override
        {
            if (!object) return E_POINTER;
            if (id == __uuidof(IUnknown) || id == __uuidof(IDropTarget))
            {
                *object = static_cast<IDropTarget*>(this);
                return S_OK;
            }
            *object = nullptr;
            return E_NOINTERFACE;
        }

        ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
        ULONG STDMETHODCALLTYPE Release() override { return 1; }

        HRESULT STDMETHODCALLTYPE DragEnter(IDataObject* data, DWORD, POINTL point, DWORD* effect) override
        {
            if (!data || !effect) return E_INVALIDARG;
            Last = ClientPoint(point);
            g_feedback.NotePosted(Runtime::EventQueue::PostDropEnter(Events, Last.X, Last.Y, Summarize(data)));
            AcceptedKinds = g_feedback.AwaitKinds();
            *effect = Effect = Choose(*effect, AcceptedKinds != 0);
            POINT at = { point.x, point.y };
            if (Helper) Helper->DragEnter(Window, data, &at, *effect);
            return S_OK;
        }

        HRESULT STDMETHODCALLTYPE DragOver(DWORD, POINTL point, DWORD* effect) override
        {
            if (!effect) return E_INVALIDARG;
            const Point32 at = ClientPoint(point);
            // OLE calls this as the drag rests, too: post only what moved.
            if (at.X != Last.X || at.Y != Last.Y)
                g_feedback.NotePosted(Runtime::EventQueue::PostDropMove(Events, at.X, at.Y));
            Last = at;
            AcceptedKinds = g_feedback.AwaitKinds();
            *effect = Effect = Choose(*effect, AcceptedKinds != 0);
            POINT screen = { point.x, point.y };
            if (Helper) Helper->DragOver(&screen, *effect);
            return S_OK;
        }

        HRESULT STDMETHODCALLTYPE DragLeave() override
        {
            AcceptedKinds = 0;
            Effect = DROPEFFECT_NONE;
            g_feedback.NoteLeft(Runtime::EventQueue::PostDropLeave(Events));
            if (Helper) Helper->DragLeave();
            return S_OK;
        }

        HRESULT STDMETHODCALLTYPE Drop(IDataObject* data, DWORD, POINTL point, DWORD* effect) override
        {
            if (!data || !effect) return E_INVALIDARG;
            const Point32 at = ClientPoint(point);
            const u32 wantedKinds = AcceptedKinds ? AcceptedKinds : g_feedback.Kinds();
            AcceptedKinds = 0;
            g_feedback.NotePosted(Runtime::EventQueue::PostDrop(Events, at.X, at.Y, ReadPayload(data, wantedKinds)));
            // OLE drops only after a DragOver showed one, so that answer stands.
            *effect = Effect & *effect;
            POINT screen = { point.x, point.y };
            if (Helper) Helper->Drop(data, &screen, *effect);
            return S_OK;
        }
    };

    DropTarget g_target;
}

bool Windowing::Internal::RegisterDropTarget(void* window, Runtime::EventQueue::Queue* events)
{
    RegisterFormats();
    g_target.Window = (HWND)window;
    g_target.Events = events;
    // The drag's image, as Explorer and browsers draw it, follows the pointer over the window too.
    if (FAILED(::CoCreateInstance(CLSID_DragDropHelper, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&g_target.Helper)))) g_target.Helper = nullptr;
    const HRESULT hr = ::RegisterDragDrop((HWND)window, &g_target);
    if (SUCCEEDED(hr)) return true;
    Log::Warn(S("Windowing: the window takes no drops from other apps (RegisterDragDrop failed, 0x%08X)"), (u32)hr);
    S_RELEASE_AND_NULL(g_target.Helper);
    return false;
}

void Windowing::Internal::RevokeDropTarget(void* window)
{
    ::RevokeDragDrop((HWND)window);
    S_RELEASE_AND_NULL(g_target.Helper);
    SAtomicStore(&g_feedback.AcceptedKinds, 0u);
}

void Windowing::SetDropAccepted(u32 acceptedKinds, u32 eventsRead) { g_feedback.Answer(acceptedKinds, eventsRead); }

Input::DropSummary Windowing::Internal::SummarizeDropData(void* dataObject)
{
    RegisterFormats();
    return Summarize((IDataObject*)dataObject);
}

Input::DropPayload* Windowing::Internal::ReadDropData(void* dataObject, u32 wantedKinds)
{
    RegisterFormats();
    return ReadPayload((IDataObject*)dataObject, wantedKinds);
}
