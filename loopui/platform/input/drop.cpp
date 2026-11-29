#include "loopui/pch_platform.h"
#include "loopui/core/time.h"
#include "loopui/platform/input/drop_internal.h"

namespace Input
{
    namespace
    {
        // The payload leads the box, so a payload's address is its box's.
        struct Box
        {
            DropPayload Payload = {};
            SArena* Arena = nullptr;
            SArray<const SChar*> Files = {};
            SArray<const SChar*> Urls = {};
            SArray<DropVirtualFile> VirtualFiles = {};
            u64 Bytes = 0;
        };

        Box* BoxOf(DropPayload* payload) { return (Box*)payload; }

        // Counts bytes against the cap, marking the payload truncated when they don't fit.
        bool Take(Box* box, u64 bytes)
        {
            if (bytes > MaxDropBytes - box->Bytes)
            {
                box->Payload.Truncated = true;
                return false;
            }
            box->Bytes += bytes;
            return true;
        }

        SChar* CopyText(Box* box, const SChar* text, u32 length)
        {
            if (!Take(box, ((u64)length + 1) * sizeof(SChar))) return nullptr;
            SChar* copy = SArena_PushArrayNoZero<SChar>(box->Arena, (size_t)length + 1);
            if (length) memcpy(copy, text, (size_t)length * sizeof(SChar));
            copy[length] = 0;
            return copy;
        }

        bool StartsWithIgnoreCase(const SChar* text, const char* prefix)
        {
            for (; *prefix; ++text, ++prefix)
                if (SChar_ToLowerAscii(*text) != (SChar)*prefix) return false;
            return true;
        }

        u32 ReadBigEndian32(const byte* bytes) { return ((u32)bytes[0] << 24) | ((u32)bytes[1] << 16) | ((u32)bytes[2] << 8) | bytes[3]; }

        u32 ReadLittle32(const byte* bytes) { return (u32)bytes[0] | ((u32)bytes[1] << 8) | ((u32)bytes[2] << 16) | ((u32)bytes[3] << 24); }

        u16 ReadLittle16(const byte* bytes) { return (u16)(bytes[0] | (bytes[1] << 8)); }

        // A channel's bits under its mask, scaled to eight bits.
        struct Channel
        {
            u32 Mask = 0;
            u32 Shift = 0;
            u32 Max = 0;
        };

        Channel MakeChannel(u32 mask)
        {
            Channel channel = { mask, 0, 0 };
            if (!mask) return channel;
            while (!((mask >> channel.Shift) & 1)) ++channel.Shift;
            channel.Max = mask >> channel.Shift;
            return channel;
        }

        u8 ReadChannel(const Channel& channel, u32 pixel)
        {
            if (!channel.Max) return 0;
            const u32 value = (pixel & channel.Mask) >> channel.Shift;
            return channel.Max == 255 ? (u8)value : (u8)(((u64)value * 255 + channel.Max / 2) / channel.Max);
        }

        // The value of an "HTML Format" header line, "Name:digits", or false when absent.
        bool HeaderOffset(const char* data, u32 headerEnd, const char* name, u32* outValue)
        {
            const u32 nameLength = (u32)strlen(name);
            for (u32 line = 0; line < headerEnd;)
            {
                u32 end = line;
                while (end < headerEnd && data[end] != '\r' && data[end] != '\n') ++end;
                if (end - line > nameLength && !memcmp(data + line, name, nameLength) && data[line + nameLength] == ':')
                {
                    u64 value = 0;
                    u32 at = line + nameLength + 1;
                    if (at < end && data[at] == '-') return false;
                    for (; at < end && data[at] >= '0' && data[at] <= '9'; ++at)
                    {
                        value = value * 10 + (u32)(data[at] - '0');
                        if (value > UINT32_MAX) return false;
                    }
                    if (at == line + nameLength + 1) return false;
                    *outValue = (u32)value;
                    return true;
                }
                line = end;
                while (line < headerEnd && (data[line] == '\r' || data[line] == '\n')) ++line;
            }
            return false;
        }

        // A marker's byte offset in data, or size when it isn't there.
        u32 Find(const char* data, u32 from, u32 size, const char* marker)
        {
            const u32 length = (u32)strlen(marker);
            for (u32 i = from; i + length <= size; ++i)
                if (!memcmp(data + i, marker, length)) return i;
            return size;
        }
    }

    const SChar* FindHtmlImageSource(SArena* arena, const SChar* html)
    {
        if (!html) return nullptr;
        for (const SChar* at = html; *at; ++at)
        {
            if (*at != u'<' || !StartsWithIgnoreCase(at + 1, "img") || !(SChar_IsSpaceAscii(at[4]) || at[4] == u'/')) continue;
            const SChar* attribute = at + 4;
            while (*attribute && *attribute != u'>')
            {
                while (SChar_IsSpaceAscii(*attribute) || *attribute == u'/') ++attribute;
                const SChar* name = attribute;
                while (*attribute && *attribute != u'=' && *attribute != u'>' && !SChar_IsSpaceAscii(*attribute)) ++attribute;
                const bool isSource = attribute - name == 3 && StartsWithIgnoreCase(name, "src");
                while (SChar_IsSpaceAscii(*attribute)) ++attribute;
                if (*attribute != u'=') continue;
                ++attribute;
                while (SChar_IsSpaceAscii(*attribute)) ++attribute;
                const SChar quote = (*attribute == u'"' || *attribute == u'\'') ? *attribute++ : 0;
                const SChar* value = attribute;
                while (*attribute && (quote ? *attribute != quote : !SChar_IsSpaceAscii(*attribute) && *attribute != u'>')) ++attribute;
                const u32 length = (u32)(attribute - value);
                if (quote && *attribute) ++attribute;
                if (!isSource) continue;

                SChar* source = SArena_PushArrayNoZero<SChar>(arena, (size_t)length + 1);
                u32 written = 0;
                struct Reference
                {
                    const char* Name;
                    SChar Character;
                };
                constexpr Reference c_references[] = { { "&amp;", u'&' }, { "&quot;", u'"' }, { "&#39;", u'\'' }, { "&apos;", u'\'' },
                    { "&lt;", u'<' }, { "&gt;", u'>' } };
                for (u32 i = 0; i < length;)
                {
                    bool replaced = false;
                    if (value[i] == u'&')
                    {
                        for (const Reference& reference : c_references)
                        {
                            const u32 size = (u32)strlen(reference.Name);
                            if (i + size > length || !StartsWithIgnoreCase(value + i, reference.Name)) continue;
                            source[written++] = reference.Character;
                            i += size;
                            replaced = true;
                            break;
                        }
                    }
                    if (!replaced) source[written++] = value[i++];
                }
                source[written] = 0;
                return source;
            }
        }
        return nullptr;
    }
}

namespace Input::Internal::Drop
{
    DropPayload* Create()
    {
        // Room for the largest payload the caps allow, and its arrays growing past one another.
        SArena* arena = SArena_Create({ .Name = "drop", .Reserve = (size_t)MaxDropBytes + (64ull << 20) });
        Box* box = SArena_Push<Box>(arena);
        *box = {};
        box->Arena = arena;
        box->Files = SArray_Make<const SChar*>(arena, 4);
        box->Urls = SArray_Make<const SChar*>(arena, 2);
        box->VirtualFiles = SArray_Make<DropVirtualFile>(arena, 2);
        return &box->Payload;
    }

    void Release(DropPayload* payload)
    {
        if (payload) SArena_Release(BoxOf(payload)->Arena);
    }

    DropSummary Summarize(const DropPayload* payload)
    {
        DropSummary summary = {};
        if (!payload) return summary;
        summary.Kinds = payload->Kinds;
        summary.FileCount = payload->FileCount;
        summary.VirtualFileCount = payload->VirtualFileCount;
        return summary;
    }

    bool AddFile(DropPayload* payload, const SChar* path, u32 length)
    {
        Box* box = BoxOf(payload);
        if (!length) return false;
        if (box->Files.Count >= MaxDropFiles)
        {
            payload->Truncated = true;
            return false;
        }
        const SChar* copy = CopyText(box, path, length);
        if (!copy) return false;
        SArray_Push(&box->Files, copy);
        payload->Files = box->Files.Data;
        payload->FileCount = box->Files.Count;
        payload->Kinds |= DropKind::Files;
        return true;
    }

    bool AddUrl(DropPayload* payload, const SChar* url, u32 length)
    {
        Box* box = BoxOf(payload);
        if (!length) return false;
        for (u32 i = 0; i < box->Urls.Count; ++i)
        {
            const SChar* known = box->Urls.Data[i];
            if (SStr_Length(known) == length && !memcmp(known, url, (size_t)length * sizeof(SChar))) return true;
        }
        if (box->Urls.Count >= MaxDropUrls)
        {
            payload->Truncated = true;
            return false;
        }
        const SChar* copy = CopyText(box, url, length);
        if (!copy) return false;
        SArray_Push(&box->Urls, copy);
        payload->Urls = box->Urls.Data;
        payload->UrlCount = box->Urls.Count;
        payload->Kinds |= DropKind::Urls;
        return true;
    }

    bool SetText(DropPayload* payload, const SChar* text, u32 length)
    {
        if (!length || payload->Text) return false;
        payload->Text = CopyText(BoxOf(payload), text, length);
        if (payload->Text) payload->Kinds |= DropKind::Text;
        return payload->Text != nullptr;
    }

    bool SetHtml(DropPayload* payload, const SChar* html, u32 length, const SChar* sourceUrl, u32 sourceUrlLength)
    {
        if (!length || payload->Html) return false;
        Box* box = BoxOf(payload);
        payload->Html = CopyText(box, html, length);
        if (!payload->Html) return false;
        if (sourceUrlLength) payload->HtmlSourceUrl = CopyText(box, sourceUrl, sourceUrlLength);
        payload->Kinds |= DropKind::Html;
        return true;
    }

    bool AddVirtualFile(DropPayload* payload, const SChar* name, u32 nameLength, u64 size, byte** outBytes)
    {
        *outBytes = nullptr;
        Box* box = BoxOf(payload);
        if (!nameLength) return false;
        const u64 nameBytes = ((u64)nameLength + 1) * sizeof(SChar);
        const u64 remaining = MaxDropBytes - box->Bytes;
        if (box->VirtualFiles.Count >= MaxDropVirtualFiles || nameBytes > remaining || size > remaining - nameBytes)
        {
            payload->Truncated = true;
            return false;
        }
        const SChar* copy = CopyText(box, name, nameLength);
        Take(box, size);
        byte* bytes = size ? SArena_PushArrayNoZero<byte>(box->Arena, (size_t)size) : nullptr;
        SArray_Push(&box->VirtualFiles, DropVirtualFile{ copy, bytes, size });
        payload->VirtualFiles = box->VirtualFiles.Data;
        payload->VirtualFileCount = box->VirtualFiles.Count;
        payload->Kinds |= DropKind::VirtualFiles;
        *outBytes = bytes;
        return true;
    }

    bool SetImagePng(DropPayload* payload, const byte* png, u32 size)
    {
        u32 width = 0, height = 0;
        if (payload->Image.Png || !ReadPngSize(png, size, &width, &height)) return false;
        Box* box = BoxOf(payload);
        if (!Take(box, size)) return false;
        byte* copy = SArena_PushArrayNoZero<byte>(box->Arena, size);
        memcpy(copy, png, size);
        payload->Image = { copy, size, width, height };
        payload->Kinds |= DropKind::Image;
        return true;
    }

    bool ReadPngSize(const byte* png, u32 size, u32* outWidth, u32* outHeight)
    {
        constexpr byte c_signature[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
        // The signature, then the IHDR chunk: its length, its type, the width and the height.
        if (!png || size < 24 || memcmp(png, c_signature, 8) || memcmp(png + 12, "IHDR", 4)) return false;
        const u32 width = ReadBigEndian32(png + 16);
        const u32 height = ReadBigEndian32(png + 20);
        if (!width || !height || width > INT32_MAX || height > INT32_MAX) return false;
        *outWidth = width;
        *outHeight = height;
        return true;
    }

    bool ParseHtmlClip(const char* data, u32 size, HtmlClip* outClip)
    {
        *outClip = {};
        if (!data || !size) return false;
        // The header runs to StartHTML, or to the first tag when that is missing.
        u32 headerEnd = 0;
        while (headerEnd < size && data[headerEnd] != '<') ++headerEnd;
        u32 startHtml = 0;
        if (HeaderOffset(data, headerEnd, "StartHTML", &startHtml) && startHtml <= size && startHtml < headerEnd) headerEnd = startHtml;
        if (headerEnd == 0 || headerEnd == size) return false;

        u32 start = 0, end = 0;
        const bool offsets = HeaderOffset(data, headerEnd, "StartFragment", &start) && HeaderOffset(data, headerEnd, "EndFragment", &end)
            && start >= headerEnd && start <= end && end <= size;
        if (!offsets)
        {
            // Some apps leave the offsets out or get them wrong; the comments mark the fragment too.
            const char* c_startMarker = "<!--StartFragment-->";
            start = Find(data, headerEnd, size, c_startMarker);
            end = Find(data, start, size, "<!--EndFragment-->");
            if (start == size || end == size) return false;
            start += (u32)strlen(c_startMarker);
        }
        // An EndFragment past a trailing zero, as some apps count it, stops at the zero.
        for (u32 i = start; i < end; ++i)
        {
            if (data[i]) continue;
            end = i;
            break;
        }
        outClip->FragmentStart = start;
        outClip->FragmentEnd = end;

        const char* c_source = "SourceURL:";
        const u32 sourceLength = (u32)strlen(c_source);
        for (u32 line = 0; line < headerEnd;)
        {
            u32 lineEnd = line;
            while (lineEnd < headerEnd && data[lineEnd] != '\r' && data[lineEnd] != '\n') ++lineEnd;
            if (lineEnd - line > sourceLength && !memcmp(data + line, c_source, sourceLength))
            {
                outClip->SourceUrlStart = line + sourceLength;
                outClip->SourceUrlEnd = lineEnd;
                break;
            }
            line = lineEnd;
            while (line < headerEnd && (data[line] == '\r' || data[line] == '\n')) ++line;
        }
        return true;
    }

    bool DecodeDib(SArena* arena, const byte* dib, u32 size, u32* outWidth, u32* outHeight, byte** outPixels)
    {
        constexpr u32 c_infoHeader = 40;
        constexpr u32 c_rgb = 0, c_bitFields = 3, c_alphaBitFields = 6;
        if (!dib || size < c_infoHeader) return false;
        const u32 headerSize = ReadLittle32(dib);
        if (headerSize < c_infoHeader || headerSize > size) return false;
        const i32 width = (i32)ReadLittle32(dib + 4);
        const i32 signedHeight = (i32)ReadLittle32(dib + 8);
        const u16 bitCount = ReadLittle16(dib + 14);
        const u32 compression = ReadLittle32(dib + 16);
        const u32 colorsUsed = ReadLittle32(dib + 32);
        if (width <= 0 || signedHeight == 0 || signedHeight == INT32_MIN || (bitCount != 24 && bitCount != 32)) return false;
        const bool topDown = signedHeight < 0;
        const u32 height = (u32)(topDown ? -signedHeight : signedHeight);
        if ((u64)width * height > (MaxDropBytes / 4)) return false;

        u64 offset = headerSize;
        Channel red = MakeChannel(0x00FF0000), green = MakeChannel(0x0000FF00), blue = MakeChannel(0x000000FF), alpha = {};
        if (compression == c_bitFields || compression == c_alphaBitFields)
        {
            if (bitCount != 32) return false;
            // The masks follow a plain info header and lie inside the later ones, at the same place:
            // red, green, blue, and alpha where the header or the compression has room for it.
            const u32 maskCount = headerSize == c_infoHeader ? (compression == c_alphaBitFields ? 4 : 3) : (headerSize >= 56 ? 4 : 3);
            if (headerSize != c_infoHeader && headerSize < c_infoHeader + 4 * maskCount) return false;
            if (c_infoHeader + 4 * maskCount > size) return false;
            red = MakeChannel(ReadLittle32(dib + c_infoHeader));
            green = MakeChannel(ReadLittle32(dib + c_infoHeader + 4));
            blue = MakeChannel(ReadLittle32(dib + c_infoHeader + 8));
            if (maskCount == 4) alpha = MakeChannel(ReadLittle32(dib + c_infoHeader + 12));
            if (headerSize == c_infoHeader) offset += 4 * maskCount;
        }
        else if (compression != c_rgb) return false;
        else if (bitCount == 32) alpha = MakeChannel(0xFF000000);
        offset += (u64)colorsUsed * 4;

        const u32 bytesPerPixel = bitCount / 8;
        const u64 stride = (((u64)width * bitCount + 31) / 32) * 4;
        if (offset > size || stride * height > size - offset) return false;

        byte* pixels = SArena_PushArrayNoZero<byte>(arena, (size_t)width * height * 4);
        bool anyAlpha = false;
        for (u32 y = 0; y < height; ++y)
        {
            const byte* row = dib + offset + stride * (topDown ? y : height - 1 - y);
            byte* out = pixels + (size_t)y * width * 4;
            for (i32 x = 0; x < width; ++x, out += 4)
            {
                const byte* source = row + (size_t)x * bytesPerPixel;
                const u32 pixel = bytesPerPixel == 4 ? ReadLittle32(source) : (u32)source[0] | ((u32)source[1] << 8) | ((u32)source[2] << 16);
                out[0] = ReadChannel(blue, pixel);
                out[1] = ReadChannel(green, pixel);
                out[2] = ReadChannel(red, pixel);
                out[3] = alpha.Mask ? ReadChannel(alpha, pixel) : 255;
                anyAlpha = anyAlpha || out[3] != 0;
            }
        }
        if (!anyAlpha)
            for (size_t i = 3; i < (size_t)width * height * 4; i += 4) pixels[i] = 255;
        *outWidth = (u32)width;
        *outHeight = height;
        *outPixels = pixels;
        return true;
    }

    void Feedback::NotePosted(bool posted)
    {
        if (posted) ++Posted;
    }

    void Feedback::NoteLeft(bool posted)
    {
        SAtomicStore(&AcceptedKinds, 0u);
        NotePosted(posted);
    }

    void Feedback::Answer(u32 acceptedKinds, u32 eventsRead)
    {
        SAtomicStore(&AcceptedKinds, acceptedKinds);
        if (SAtomicExchange(&Read, eventsRead) != eventsRead) SEventSignal(&Answered);
    }

    u32 Feedback::AwaitKinds(u64 patienceUs)
    {
        const u64 start = Time::GetTickCountUs();
        while ((i32)(Posted - SAtomicLoad(&Read)) > 0)
        {
            const u64 waited = Time::GetTickCountUs() - start;
            if (waited >= patienceUs) break;
            SEventWaitFor(&Answered, (u32)((patienceUs - waited + 999) / 1000));
        }
        return SAtomicLoad(&AcceptedKinds);
    }

    u32 Feedback::Kinds() const { return SAtomicLoad(&AcceptedKinds); }
}
