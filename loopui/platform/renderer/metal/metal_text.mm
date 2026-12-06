#include "loopui/pch_platform.h"
#include "loopui/core/emoji_internal.h"
#include "loopui/platform/icons/icons_internal.h"
#include "loopui/platform/renderer/renderer_internal.h"
#include "loopui/platform/renderer/internal/glyph_atlas.h"
#include "loopui/platform/renderer/metal/metal_renderer_internal.h"
#include "loopui/platform/renderer/internal/text_policy.h"
#include "loopui/platform/renderer/internal/text_shaper.h"
#include "loopui/platform/text/text.h"

namespace Renderer
{
    namespace
    {
        static_assert(sizeof(SChar) == sizeof(UniChar));

        constexpr u32 c_maxCachedFonts = 64;
        constexpr u32 c_maxPhysicalFonts = 64;
        constexpr u32 c_maxRegisteredFonts = 32;
        constexpr u32 c_initialScratchDimension = 128;

        constexpr u32 c_stagingBufferBytes = 1u << 20;
        constexpr u32 c_blitRowAlignment = 256;

        struct FontCacheEntry
        {
            SChar Family[MAX_FONT_FAMILY_NAME] = {};
            u16 Size = 0;
            u16 StyleFlags = 0;
            void* FontHandle = nullptr;
            u64 FontId = 0;
            FontMetrics Metrics = {};
            bool IsColor = false;
        };

        struct PhysicalFontEntry
        {
            u64 FontId = 0;
            u16 PhysicalSize64 = 0;
            void* FontHandle = nullptr;
        };

        struct RasterScratch
        {
            CGContextRef Context = nullptr;
            u8* Pixels = nullptr;
            u32 Width = 0;
            u32 Height = 0;
            u32 Stride = 0;
        };

        struct TextState
        {
            FontCacheEntry Fonts[c_maxCachedFonts] = {};
            u32 FontCount = 0;
            PhysicalFontEntry PhysicalFonts[c_maxPhysicalFonts] = {};
            u32 PhysicalFontCount = 0;
            RasterScratch GrayScratch = {};
            RasterScratch ColorScratch = {};
            void* StagingBuffers[c_maxFramesInFlight] = {};
            u32 StagingSlot = 0;
            u32 StagingUsed = 0;
            void* RegisteredFonts[c_maxRegisteredFonts] = {};
            u32 RegisteredFontCount = 0;
        };
        static_assert(std::is_trivially_destructible_v<TextState>);

        TextState* g_textState = nullptr;

        CGColorSpaceRef GrayColorSpace()
        {
            static CGColorSpaceRef s_space = CGColorSpaceCreateDeviceGray();
            return s_space;
        }

        CGColorSpaceRef RgbColorSpace()
        {
            static CGColorSpaceRef s_space = CGColorSpaceCreateDeviceRGB();
            return s_space;
        }

        FontMetrics MetricsOfFont(CTFontRef font)
        {
            FontMetrics metrics = {};
            if (!font) return metrics;
            metrics.Ascent = (f32)CTFontGetAscent(font);
            metrics.Descent = (f32)CTFontGetDescent(font);
            metrics.Leading = max(0.0f, (f32)CTFontGetLeading(font));
            metrics.LineHeight = metrics.Ascent + metrics.Descent + metrics.Leading;
            metrics.CapHeight = (f32)CTFontGetCapHeight(font);
            metrics.UnderlineOffset = -(f32)CTFontGetUnderlinePosition(font);
            metrics.UnderlineThickness = max(1.0f, (f32)CTFontGetUnderlineThickness(font));
            metrics.StrikethroughOffset = -(f32)CTFontGetXHeight(font) * 0.5f;
            metrics.StrikethroughThickness = metrics.UnderlineThickness;

            UniChar character = u'M';
            CGGlyph glyph = 0;
            if (CTFontGetGlyphsForCharacters(font, &character, &glyph, 1))
            {
                CGSize advance = {};
                CTFontGetAdvancesForGlyphs(font, kCTFontOrientationHorizontal, &glyph, &advance, 1);
                metrics.CharWidth = (f32)advance.width;
            }
            return metrics;
        }

        bool IsColorFont(CTFontRef font) { return font && (CTFontGetSymbolicTraits(font) & kCTFontColorGlyphsTrait) != 0; }

        u16 FontStyleFlags(u16 flags) { return flags & (TextStyle_Bold | TextStyle_Italic); }

        NSString* StringFromSChars(const SChar* characters, u32 length)
        {
            if (!characters) return @"";
            return [[NSString alloc] initWithCharacters:(const unichar*)characters length:length];
        }

        u64 HashBytes(const void* bytes, size_t size, u64 seed)
        {
            const u8* current = (const u8*)bytes;
            u64 hash = seed;
            for (size_t index = 0; index < size; ++index)
            {
                hash ^= current[index];
                hash *= 1099511628211ull;
            }
            return hash;
        }

        u64 HashCFString(CFStringRef string)
        {
            if (!string) return 0;
            const CFIndex length = CFStringGetLength(string);
            u64 hash = 1469598103934665603ull;
            UniChar buffer[128];
            for (CFIndex start = 0; start < length;)
            {
                const CFIndex count = std::min<CFIndex>(128, length - start);
                CFStringGetCharacters(string, CFRangeMake(start, count), buffer);
                hash = HashBytes(buffer, count * sizeof(UniChar), hash);
                start += count;
            }
            return hash;
        }

        u64 HashFont(CTFontRef font)
        {
            if (!font) return 0;
            CFStringRef name = CTFontCopyPostScriptName(font);
            u64 hash = HashCFString(name);
            if (name) CFRelease(name);
            const CTFontSymbolicTraits traits = CTFontGetSymbolicTraits(font);
            hash = HashBytes(&traits, sizeof(traits), hash);
            return hash;
        }

        void ReleaseFontEntry(FontCacheEntry* entry)
        {
            if (entry->FontHandle)
            {
                CFRelease((CTFontRef)entry->FontHandle);
                entry->FontHandle = nullptr;
            }
            *entry = {};
        }

        void ClearPhysicalFontCache()
        {
            if (!g_textState) return;
            for (u32 index = 0; index < g_textState->PhysicalFontCount; ++index)
            {
                if (g_textState->PhysicalFonts[index].FontHandle)
                {
                    CFRelease((CTFontRef)g_textState->PhysicalFonts[index].FontHandle);
                    g_textState->PhysicalFonts[index].FontHandle = nullptr;
                }
            }
            g_textState->PhysicalFontCount = 0;
        }

        void ReleaseRasterScratch(RasterScratch* scratch)
        {
            if (!scratch) return;
            if (scratch->Context) CGContextRelease(scratch->Context);
            if (scratch->Pixels) free(scratch->Pixels);
            *scratch = {};
        }

        bool EnsureRasterScratch(RasterScratch* scratch, u32 width, u32 height, bool isColor)
        {
            if (scratch->Context && scratch->Width >= width && scratch->Height >= height) return true;

            u32 allocW = scratch->Width ? scratch->Width : c_initialScratchDimension;
            u32 allocH = scratch->Height ? scratch->Height : c_initialScratchDimension;
            while (allocW < width) allocW = min((u32)GlyphAtlas::c_pageDimension, allocW * 2);
            while (allocH < height) allocH = min((u32)GlyphAtlas::c_pageDimension, allocH * 2);
            if (allocW < width || allocH < height) return false;

            const u32 bytesPerPixel = isColor ? 4u : 1u;
            const u32 stride = allocW * bytesPerPixel;
            u8* pixels = (u8*)malloc((size_t)stride * allocH);
            if (!pixels) return false;

            const CGBitmapInfo colorBitmapInfo = (CGBitmapInfo)kCGBitmapByteOrder32Little | (CGBitmapInfo)kCGImageAlphaPremultipliedFirst;
            CGContextRef context = isColor ? CGBitmapContextCreate(pixels, allocW, allocH, 8, stride, RgbColorSpace(), colorBitmapInfo)
                                           : CGBitmapContextCreate(pixels, allocW, allocH, 8, stride, GrayColorSpace(), kCGImageAlphaNone);
            if (!context)
            {
                free(pixels);
                return false;
            }

            CGContextSetTextMatrix(context, CGAffineTransformIdentity);
            CGContextSetAllowsAntialiasing(context, true);
            CGContextSetShouldAntialias(context, true);
            CGContextSetAllowsFontSmoothing(context, false);
            CGContextSetShouldSmoothFonts(context, false);
            if (isColor) CGContextSetRGBFillColor(context, 1.0, 1.0, 1.0, 1.0);
            else CGContextSetGrayFillColor(context, 1.0, 1.0);

            ReleaseRasterScratch(scratch);
            scratch->Context = context;
            scratch->Pixels = pixels;
            scratch->Width = allocW;
            scratch->Height = allocH;
            scratch->Stride = stride;
            return true;
        }

        struct GlyphBox
        {
            i32 Left;
            i32 TopOffset;
            i32 BottomOffset;
            u32 Width;
            u32 Height;
            f32 PhaseX;
            f32 PhaseY;
        };

        GlyphBox ComputeGlyphBox(CGRect bounds, u8 phaseIndexX, u8 phaseIndexY)
        {
            const f32 phaseX = (f32)phaseIndexX / (f32)GlyphAtlas::c_subpixelPhaseCountX;
            const f32 phaseY = (f32)phaseIndexY / (f32)GlyphAtlas::c_subpixelPhaseCountY;
            const i32 left = (i32)floorf((f32)CGRectGetMinX(bounds) + phaseX) - 2;
            const i32 right = (i32)ceilf((f32)CGRectGetMaxX(bounds) + phaseX) + 2;
            const i32 topOffset = (i32)floorf(phaseY - (f32)CGRectGetMaxY(bounds)) - 2;
            const i32 bottomOffset = (i32)ceilf(phaseY - (f32)CGRectGetMinY(bounds)) + 2;
            return { left, topOffset, bottomOffset, (u32)max(1, right - left), (u32)max(1, bottomOffset - topOffset), phaseX, phaseY };
        }

        u8* CopyScratchRows(const RasterScratch& scratch, SArena* arena, u32 rowBytes, u32 height)
        {
            u8* pixels = (u8*)SArena_Alloc(arena, (size_t)rowBytes * height, 16);
            for (u32 row = 0; row < height; ++row)
            {
                memcpy(pixels + (size_t)row * rowBytes, scratch.Pixels + (size_t)row * scratch.Stride, rowBytes);
            }
            return pixels;
        }

        CTFontRef GetPhysicalFont(CTFontRef logicalFont, u64 fontId, u16 physicalSize64, bool* outOwned)
        {
            *outOwned = false;
            if (!logicalFont) return nullptr;
            const CGFloat physicalSize = (CGFloat)physicalSize64 / 64.0;
            if (fabs(CTFontGetSize(logicalFont) - physicalSize) < 0.001) return logicalFont;

            if (g_textState && fontId != 0)
            {
                for (u32 index = 0; index < g_textState->PhysicalFontCount; ++index)
                {
                    const PhysicalFontEntry& entry = g_textState->PhysicalFonts[index];
                    if (entry.FontId == fontId && entry.PhysicalSize64 == physicalSize64)
                    {
                        return (CTFontRef)entry.FontHandle;
                    }
                }
            }

            CTFontRef created = CTFontCreateCopyWithAttributes(logicalFont, physicalSize, nullptr, nullptr);
            if (!created) return nullptr;
            if (!g_textState || fontId == 0)
            {
                *outOwned = true;
                return created;
            }

            if (g_textState->PhysicalFontCount >= c_maxPhysicalFonts)
            {
                if (g_textState->PhysicalFonts[0].FontHandle) CFRelease((CTFontRef)g_textState->PhysicalFonts[0].FontHandle);
                memmove(&g_textState->PhysicalFonts[0], &g_textState->PhysicalFonts[1],
                    sizeof(PhysicalFontEntry) * (c_maxPhysicalFonts - 1));
                g_textState->PhysicalFontCount = c_maxPhysicalFonts - 1;
            }
            g_textState->PhysicalFonts[g_textState->PhysicalFontCount++] = { fontId, physicalSize64, (void*)created };
            return created;
        }

        CTFontRef CreateFont(const SChar* family, u16 size, u16 styleFlags)
        {
            NSString* familyName = StringFromSChars(family, (u32)SStr_Length(family));
            CTFontRef font = CTFontCreateWithName((__bridge CFStringRef)familyName, (CGFloat)size, nullptr);

            CFStringRef actualFamily = font ? CTFontCopyFamilyName(font) : nullptr;
            const bool familyMatched =
                actualFamily && [familyName caseInsensitiveCompare:(__bridge NSString*)actualFamily] == NSOrderedSame;
            if (actualFamily) CFRelease(actualFamily);

            if (!font || !familyMatched)
            {
                if (font) CFRelease(font);
                const SChar* fallback = ::Text::Typography::FamilyName(::Text::Typography::FontRole::UI);
                NSString* fallbackName = StringFromSChars(fallback, (u32)SStr_Length(fallback));
                font = CTFontCreateWithName((__bridge CFStringRef)fallbackName, (CGFloat)size, nullptr);
                Log::Info("Metal renderer: font '%s' was not found; using the system UI font", familyName.UTF8String);
            }
            if (!font) font = CTFontCreateUIFontForLanguage(kCTFontUIFontSystem, (CGFloat)size, nullptr);
            if (!font) return nullptr;

            CTFontSymbolicTraits desired = 0;
            if (styleFlags & TextStyle_Bold) desired |= kCTFontBoldTrait;
            if (styleFlags & TextStyle_Italic) desired |= kCTFontItalicTrait;
            if (desired != 0)
            {
                CTFontRef styled = CTFontCreateCopyWithSymbolicTraits(font, (CGFloat)size, nullptr, desired, desired);
                if (styled)
                {
                    CFRelease(font);
                    font = styled;
                }
            }
            return font;
        }

        FontCacheEntry* GetFont(const SChar* requestedFamily, u16 requestedSize, u16 requestedStyle)
        {
            const SChar* family = TextPolicy::ResolveFamily(requestedFamily);
            const u16 size = TextPolicy::ResolveSize(requestedSize);
            const u16 style = FontStyleFlags(requestedStyle);

            for (u32 index = 0; index < g_textState->FontCount; ++index)
            {
                FontCacheEntry* entry = &g_textState->Fonts[index];
                if (entry->Size == size && entry->StyleFlags == style && SStr_Compare(entry->Family, family) == 0)
                {
                    return entry;
                }
            }

            u32 slot = g_textState->FontCount;
            if (slot >= c_maxCachedFonts)
            {
                ReleaseFontEntry(&g_textState->Fonts[0]);
                memmove(&g_textState->Fonts[0], &g_textState->Fonts[1], sizeof(FontCacheEntry) * (c_maxCachedFonts - 1));
                slot = c_maxCachedFonts - 1;
                g_textState->FontCount = slot;
            }

            CTFontRef font = CreateFont(family, size, style);
            if (!font) S_FAIL(S("CoreText could not create a font"));

            FontCacheEntry* entry = &g_textState->Fonts[g_textState->FontCount++];
            *entry = {};
            SStr_Copy(entry->Family, family);
            entry->Size = size;
            entry->StyleFlags = style;
            entry->FontHandle = (void*)font;
            entry->FontId = HashFont(font);
            entry->Metrics = MetricsOfFont(font);
            entry->IsColor = IsColorFont(font);
            return entry;
        }

        u16 PhysicalSize64ForLogicalSize(f32 logicalSize)
        {
            const f32 physical = logicalSize * (g_frameState ? g_frameState->DpiScale : 1.0f);
            return (u16)min(65535u, (u32)lroundf(physical * 64.0f));
        }

        static_assert(GlyphAtlas::c_pageDimension == LoopUIGlyphAtlasDimension);

        void PushAtlasEntry(const GlyphAtlas::Entry* entry, f32 positionX, f32 positionY, u32 packedColor, bool cpuCull)
        {
            if (!entry) return;
            const u32 flags = entry->IsColor ? (u32)LoopUIShadingTypeColorGlyph : (u32)LoopUIShadingTypeGlyphGrayscale;
            DrawListPushGlyph(entry->PageHandle, positionX, positionY, entry->X, entry->Y, entry->Width, entry->Height, packedColor, flags, cpuCull);
        }

        // Transparent pixels around each symbol in the atlas, so sampling never reaches a neighbour.
        // They are not part of the symbol's size.
        constexpr u32 c_symbolPadding = 2;
        f32 SymbolContentExtent(u16 rasterExtent) { return (f32)(rasterExtent > 2u * c_symbolPadding ? rasterExtent - 2u * c_symbolPadding : 0u); }

        void RecordSystemSymbol(const GlyphAtlas::Entry* entry, f32 logicalX, f32 logicalY, Color color)
        {
            if (!entry) return;
            f32 transformedX;
            f32 transformedY;
            TransformPoint(logicalX, logicalY, g_frameState->CurrentTransform, transformedX, transformedY);
            const f32 dpi = g_frameState->DpiScale;
            const f32 positionX = transformedX * dpi;
            const f32 positionY = transformedY * dpi;
            PushAtlasEntry(entry, positionX, positionY, PackGlyphColor(color, g_frameState->CurrentOpacity), true);
        }

        struct CoreTextShapedOwner
        {
            u32 RefCount = 1;
            CFStringRef String = nullptr;
            CFMutableAttributedStringRef Attributed = nullptr;
            CTLineRef Line = nullptr;
            CTFontRef BaseFont = nullptr;
        };

        struct ResolvedTextStyle
        {
            u16 StyleFlags = TextStyle_None;
        };

        ResolvedTextStyle ResolveTextStyle(const Text::ShapeRequest& request, u32 position)
        {
            ResolvedTextStyle result = { request.StyleFlags };
            if (!request.Spans) return result;

            u32 cursor = 0;
            for (u32 index = 0; index < request.SpanCount; ++index)
            {
                u32 start = request.Spans[index].Start;
                if (start >= request.Length) break;
                const u64 rawEnd = (u64)start + request.Spans[index].Length;
                u32 end = rawEnd > request.Length ? request.Length : (u32)rawEnd;
                start = max(start, cursor);
                if (start >= end) continue;
                if (position < start) break;
                if (position < end)
                {
                    result.StyleFlags = request.Spans[index].StyleFlags;
                    return result;
                }
                cursor = end;
            }
            return result;
        }

        u32 NextComposedBoundary(CFStringRef string, u32 length, u32 index)
        {
            if (!string || index >= length) return length;
            const CFRange range = CFStringGetRangeOfComposedCharactersAtIndex(string, index);
            if (range.location == kCFNotFound || range.length <= 0) return min(index + 1, length);
            const u64 end = (u64)range.location + (u64)range.length;
            return min(length, max(index + 1, (u32)std::min<u64>(end, UINT32_MAX)));
        }

        void DestroyCoreTextOwner(CoreTextShapedOwner* owner)
        {
            if (!owner) return;
            if (owner->Line) CFRelease(owner->Line);
            if (owner->Attributed) CFRelease(owner->Attributed);
            if (owner->String) CFRelease(owner->String);
            if (owner->BaseFont) CFRelease(owner->BaseFont);
            delete owner;
        }

        void RetainCoreTextOwner(CoreTextShapedOwner* owner)
        {
            if (owner) owner->RefCount++;
        }

        void ReleaseCoreTextOwner(CoreTextShapedOwner* owner)
        {
            if (owner && --owner->RefCount == 0) DestroyCoreTextOwner(owner);
        }

        CoreTextShapedOwner* CreateCoreTextOwner(const Text::ShapeRequest& request, const FontCacheEntry** outBaseFont)
        {
            FontCacheEntry* baseFont = GetFont(request.FontFamily, request.FontSize, request.StyleFlags);
            if (!baseFont || !baseFont->FontHandle) return nullptr;
            if (outBaseFont) *outBaseFont = baseFont;

            CoreTextShapedOwner* owner = new CoreTextShapedOwner();
            owner->BaseFont = (CTFontRef)CFRetain((CTFontRef)baseFont->FontHandle);
            owner->String = CFStringCreateWithCharacters(kCFAllocatorDefault, (const UniChar*)request.Text, request.Length);
            if (!owner->String)
            {
                ReleaseCoreTextOwner(owner);
                return nullptr;
            }

            owner->Attributed = CFAttributedStringCreateMutable(kCFAllocatorDefault, request.Length);
            if (!owner->Attributed)
            {
                ReleaseCoreTextOwner(owner);
                return nullptr;
            }
            CFAttributedStringReplaceString(owner->Attributed, CFRangeMake(0, 0), owner->String);
            CFAttributedStringSetAttribute(owner->Attributed, CFRangeMake(0, request.Length), kCTFontAttributeName, owner->BaseFont);
            CFAttributedStringSetAttribute(owner->Attributed, CFRangeMake(0, request.Length), kCTLigatureAttributeName,
                (__bridge CFNumberRef) @1);

            if (request.Spans && request.SpanCount > 0)
            {
                for (u32 start = 0; start < request.Length;)
                {
                    const ResolvedTextStyle style = ResolveTextStyle(request, start);
                    u32 end = NextComposedBoundary(owner->String, request.Length, start);
                    while (end < request.Length)
                    {
                        const ResolvedTextStyle next = ResolveTextStyle(request, end);
                        if (FontStyleFlags(next.StyleFlags) != FontStyleFlags(style.StyleFlags)) break;
                        end = NextComposedBoundary(owner->String, request.Length, end);
                    }

                    if (FontStyleFlags(style.StyleFlags) != baseFont->StyleFlags)
                    {
                        FontCacheEntry* font = GetFont(request.FontFamily, request.FontSize, style.StyleFlags);
                        CFAttributedStringSetAttribute(owner->Attributed, CFRangeMake(start, end - start), kCTFontAttributeName,
                            font->FontHandle);
                    }
                    start = end;
                }
            }

            owner->Line = CTLineCreateWithAttributedString(owner->Attributed);
            if (!owner->Line)
            {
                ReleaseCoreTextOwner(owner);
                return nullptr;
            }
            return owner;
        }

        inline bool IsPrintableAscii(SChar c) { return c >= 0x20 && c < 0x7F; }

        CFRange ComposedRangeForIndex(const SChar* text, CFStringRef string, u32 length, CFIndex index)
        {
            if (!string || index < 0 || index >= (CFIndex)length) return CFRangeMake(kCFNotFound, 0);
            const u32 pos = (u32)index;
            if (text && IsPrintableAscii(text[pos]) && (pos == 0 || IsPrintableAscii(text[pos - 1]))
                && (pos + 1 >= length || IsPrintableAscii(text[pos + 1])))
            {
                return CFRangeMake(index, 1);
            }
            CFRange range = CFStringGetRangeOfComposedCharactersAtIndex(string, index);
            if (range.location == kCFNotFound || range.length <= 0) return CFRangeMake(index, 1);
            const CFIndex end = std::min<CFIndex>((CFIndex)length, range.location + range.length);
            range.location = std::max<CFIndex>(0, range.location);
            range.length = std::max<CFIndex>(0, end - range.location);
            return range;
        }

        bool PopulateCoreTextShape(const Text::ShapeRequest& request, CFStringRef string, CTLineRef line,
            const FontCacheEntry* baseFontEntry, SArena* arena, Text::ShapedText* outText)
        {
            CTFontRef baseFont = baseFontEntry ? (CTFontRef)baseFontEntry->FontHandle : nullptr;
            if (!string || !line || !baseFont || !arena || !outText) return false;

            CFArrayRef nativeRuns = CTLineGetGlyphRuns(line);
            const CFIndex nativeRunCount = nativeRuns ? CFArrayGetCount(nativeRuns) : 0;
            const CFIndex nativeGlyphCapacity = CTLineGetGlyphCount(line);
            if (nativeGlyphCapacity < 0 || (u64)nativeGlyphCapacity > UINT32_MAX) return false;
            const u32 glyphCapacity = (u32)nativeGlyphCapacity;

            *outText = {};
            outText->TextLength = request.Length;
            outText->Glyphs = glyphCapacity ? (Text::ShapedGlyph*)SArena_Alloc(arena, (size_t)glyphCapacity * sizeof(Text::ShapedGlyph),
                                                  alignof(Text::ShapedGlyph))
                                            : nullptr;
            outText->Clusters = glyphCapacity ? (Text::ShapedCluster*)SArena_Alloc(arena,
                                                    (size_t)glyphCapacity * sizeof(Text::ShapedCluster), alignof(Text::ShapedCluster))
                                              : nullptr;
            outText->LogicalClusters =
                glyphCapacity ? (u32*)SArena_Alloc(arena, (size_t)glyphCapacity * sizeof(u32), alignof(u32)) : nullptr;
            outText->Runs = glyphCapacity ? (Text::ShapedRun*)SArena_Alloc(arena, (size_t)glyphCapacity * sizeof(Text::ShapedRun),
                                                alignof(Text::ShapedRun))
                                          : nullptr;
            outText->CaretOffsets = (f32*)SArena_Alloc(arena, ((size_t)request.Length + 1) * sizeof(f32), alignof(f32));

            CGFloat ascent = 0.0;
            CGFloat descent = 0.0;
            CGFloat leading = 0.0;
            outText->Width = (f32)CTLineGetTypographicBounds(line, &ascent, &descent, &leading);
            outText->PrimaryMetrics = baseFontEntry->Metrics;
            outText->PrimaryMetrics.Ascent = (f32)ascent;
            outText->PrimaryMetrics.Descent = (f32)descent;
            outText->PrimaryMetrics.Leading = max(0.0f, (f32)leading);
            outText->PrimaryMetrics.LineHeight =
                outText->PrimaryMetrics.Ascent + outText->PrimaryMetrics.Descent + outText->PrimaryMetrics.Leading;
            outText->RasterGeneration = 0;

            SArenaScope temporary(arena);
            u32 glyphCount = 0;
            u32 clusterCount = 0;
            u32 runCount = 0;
            bool hasRtl = false;
            for (CFIndex nativeRunIndex = 0; nativeRunIndex < nativeRunCount; ++nativeRunIndex)
            {
                CTRunRef nativeRun = (CTRunRef)CFArrayGetValueAtIndex(nativeRuns, nativeRunIndex);
                const CFIndex nativeGlyphCount = CTRunGetGlyphCount(nativeRun);
                if (nativeGlyphCount <= 0) continue;

                SArenaScope runScratch(arena);
                const CGGlyph* nativeGlyphs = CTRunGetGlyphsPtr(nativeRun);
                if (!nativeGlyphs)
                {
                    CGGlyph* copy = (CGGlyph*)SArena_Alloc(arena, (size_t)nativeGlyphCount * sizeof(CGGlyph), alignof(CGGlyph));
                    CTRunGetGlyphs(nativeRun, CFRangeMake(0, 0), copy);
                    nativeGlyphs = copy;
                }
                const CGPoint* nativePositions = CTRunGetPositionsPtr(nativeRun);
                if (!nativePositions)
                {
                    CGPoint* copy = (CGPoint*)SArena_Alloc(arena, (size_t)nativeGlyphCount * sizeof(CGPoint), alignof(CGPoint));
                    CTRunGetPositions(nativeRun, CFRangeMake(0, 0), copy);
                    nativePositions = copy;
                }
                const CGSize* nativeAdvances = CTRunGetAdvancesPtr(nativeRun);
                if (!nativeAdvances)
                {
                    CGSize* copy = (CGSize*)SArena_Alloc(arena, (size_t)nativeGlyphCount * sizeof(CGSize), alignof(CGSize));
                    CTRunGetAdvances(nativeRun, CFRangeMake(0, 0), copy);
                    nativeAdvances = copy;
                }
                const CFIndex* nativeIndices = CTRunGetStringIndicesPtr(nativeRun);
                if (!nativeIndices)
                {
                    CFIndex* copy = (CFIndex*)SArena_Alloc(arena, (size_t)nativeGlyphCount * sizeof(CFIndex), alignof(CFIndex));
                    CTRunGetStringIndices(nativeRun, CFRangeMake(0, 0), copy);
                    nativeIndices = copy;
                }

                CFDictionaryRef attributes = CTRunGetAttributes(nativeRun);
                CTFontRef font = attributes ? (CTFontRef)CFDictionaryGetValue(attributes, kCTFontAttributeName) : nullptr;
                if (!font) font = baseFont;

                const bool isBaseFont = font == baseFont;
                const u64 fontId = isBaseFont ? baseFontEntry->FontId : HashFont(font);
                const FontMetrics metrics = isBaseFont ? baseFontEntry->Metrics : MetricsOfFont(font);
                const f32 fontSize = isBaseFont ? (f32)baseFontEntry->Size : (f32)CTFontGetSize(font);
                const bool isColor = isBaseFont ? baseFontEntry->IsColor : IsColorFont(font);
                const bool isRightToLeft = (CTRunGetStatus(nativeRun) & kCTRunStatusRightToLeft) != 0;
                if (isRightToLeft) hasRtl = true;
                const u8 bidiLevel = isRightToLeft ? 1 : 0;
                const CFRange nativeStringRange = CTRunGetStringRange(nativeRun);
                const u32 nativeStart =
                    nativeStringRange.location == kCFNotFound
                    ? 0
                    : min(request.Length, (u32)std::max<CFIndex>(0, nativeStringRange.location));
                const u64 rawNativeEnd =
                    (u64)nativeStart
                    + (nativeStringRange.location == kCFNotFound ? 0 : (u64)std::max<CFIndex>(0, nativeStringRange.length));
                const u32 nativeEnd = min(request.Length, (u32)std::min<u64>(rawNativeEnd, UINT32_MAX));
                u32 previousBoundary = nativeEnd;
                u16 currentOutputRun = UINT16_MAX;
                ResolvedTextStyle currentStyle = {};

                for (CFIndex groupStart = 0; groupStart < nativeGlyphCount;)
                {
                    const CFRange composed = ComposedRangeForIndex(request.Text, string, request.Length, nativeIndices[groupStart]);
                    const CFIndex clusterKey = composed.location;
                    CFIndex groupEnd = groupStart + 1;
                    while (groupEnd < nativeGlyphCount)
                    {
                        const CFRange nextComposed = ComposedRangeForIndex(request.Text, string, request.Length, nativeIndices[groupEnd]);
                        if (nextComposed.location != clusterKey) break;
                        ++groupEnd;
                    }

                    u32 textStart = request.Length;
                    u32 textEnd = request.Length;
                    if (clusterKey != kCFNotFound)
                    {
                        textStart = min(request.Length, (u32)std::max<CFIndex>(0, clusterKey));
                        const u32 composedEnd =
                            min(request.Length, (u32)std::max<CFIndex>(composed.location, composed.location + composed.length));
                        if (isRightToLeft)
                        {
                            textEnd = max(composedEnd, previousBoundary);
                            previousBoundary = textStart;
                        }
                        else
                        {
                            textEnd = max(composedEnd, nativeEnd);
                            if (groupEnd < nativeGlyphCount)
                            {
                                const CFRange nextComposed =
                                    ComposedRangeForIndex(request.Text, string, request.Length, nativeIndices[groupEnd]);
                                if (nextComposed.location != kCFNotFound && nextComposed.location > (CFIndex)textStart)
                                {
                                    textEnd = min(textEnd, (u32)nextComposed.location);
                                }
                            }
                        }
                        textEnd = min(request.Length, textEnd);
                        if (textEnd <= textStart) textEnd = min(request.Length, max(textStart + 1, composedEnd));
                    }

                    const ResolvedTextStyle style = ResolveTextStyle(request, textStart < request.Length ? textStart : nativeStart);
                    const bool startsOutputRun = currentOutputRun == UINT16_MAX || style.StyleFlags != currentStyle.StyleFlags;
                    if (startsOutputRun)
                    {
                        if (runCount >= UINT16_MAX)
                        {
                            return false;
                        }
                        currentOutputRun = (u16)runCount++;
                        currentStyle = style;
                        Text::ShapedRun& outputRun = outText->Runs[currentOutputRun];
                        outputRun = {};
                        outputRun.FontHandle = font;
                        outputRun.FontId = fontId;
                        outputRun.Metrics = metrics;
                        outputRun.GlyphStart = glyphCount;
                        outputRun.FontSize = fontSize;
                        outputRun.StyleFlags = style.StyleFlags;
                        outputRun.BidiLevel = bidiLevel;
                    }

                    const u32 groupGlyphStart = glyphCount;
                    const u32 groupGlyphCount = (u32)(groupEnd - groupStart);
                    if (groupGlyphCount > UINT16_MAX)
                    {
                        return false;
                    }
                    f32 clusterX = (f32)nativePositions[groupStart].x;
                    f64 advanceSum = 0.0;
                    for (CFIndex glyphIndex = groupStart; glyphIndex < groupEnd; ++glyphIndex)
                    {
                        Text::ShapedGlyph& glyph = outText->Glyphs[glyphCount++];
                        glyph = {};
                        glyph.X = (f32)nativePositions[glyphIndex].x;
                        glyph.Y = -(f32)nativePositions[glyphIndex].y;
                        glyph.GlyphIndex = (u16)nativeGlyphs[glyphIndex];
                        glyph.RunIndex = currentOutputRun;
                        if (glyph.X < clusterX) clusterX = glyph.X;
                        advanceSum += nativeAdvances[glyphIndex].width;
                    }
                    outText->Runs[currentOutputRun].GlyphCount += groupGlyphCount;

                    f32 clusterAdvance = fabsf((f32)advanceSum);
                    u16 textLength = 0;
                    if (textStart < request.Length && textEnd > textStart)
                    {
                        const u32 rawTextLength = textEnd - textStart;
                        if (rawTextLength > UINT16_MAX)
                        {
                            return false;
                        }
                        textLength = (u16)rawTextLength;
                        if (clusterAdvance <= 0.0f)
                        {
                            CGFloat secA = 0.0;
                            CGFloat secB = 0.0;
                            const f32 offsetA = (f32)CTLineGetOffsetForStringIndex(line, textStart, &secA);
                            const f32 offsetB = (f32)CTLineGetOffsetForStringIndex(line, textEnd, &secB);
                            clusterX = min(offsetA, offsetB);
                            clusterAdvance = fabsf(offsetB - offsetA);
                        }
                    }

                    Text::ShapedCluster cluster = {};
                    cluster.TextStart = textStart;
                    cluster.GlyphStart = groupGlyphStart;
                    cluster.X = clusterX;
                    cluster.Advance = clusterAdvance;
                    cluster.TextLength = textLength;
                    cluster.GlyphCount = (u16)groupGlyphCount;
                    cluster.RunIndex = currentOutputRun;
                    cluster.BidiLevel = bidiLevel;
                    cluster.IsColor = isColor;

                    if (textLength > 0 && clusterCount > 0)
                    {
                        Text::ShapedCluster& previous = outText->Clusters[clusterCount - 1];
                        if (previous.TextStart == cluster.TextStart && previous.TextLength == cluster.TextLength
                            && previous.GlyphStart + previous.GlyphCount == cluster.GlyphStart
                            && (u32)previous.GlyphCount + cluster.GlyphCount <= UINT16_MAX)
                        {
                            previous.GlyphCount += cluster.GlyphCount;
                        }
                        else
                        {
                            outText->Clusters[clusterCount++] = cluster;
                        }
                    }
                    else
                    {
                        outText->Clusters[clusterCount++] = cluster;
                    }

                    groupStart = groupEnd;
                }
            }

            outText->GlyphCount = glyphCount;
            outText->ClusterCount = clusterCount;
            outText->RunCount = runCount;

            for (u32 clusterIndex = 0; clusterIndex < clusterCount; ++clusterIndex)
            {
                Text::ShapedCluster& cluster = outText->Clusters[clusterIndex];
                if (cluster.IsColor || cluster.TextLength == 0 || cluster.TextStart + cluster.TextLength > request.Length) continue;
                if (cluster.TextLength == 1 && request.Text[cluster.TextStart] < 0x80) continue;
                if (Emoji::MatchEmojiCluster(request.Text, request.Length, cluster.TextStart) == cluster.TextLength)
                {
                    cluster.IsColor = true;
                }
            }

            if (clusterCount > 1)
            {
                std::stable_sort(outText->Clusters, outText->Clusters + clusterCount,
                    [](const Text::ShapedCluster& left, const Text::ShapedCluster& right)
                    {
                        if (left.X != right.X) return left.X < right.X;
                        if (left.Advance != right.Advance) return left.Advance < right.Advance;
                        return left.TextStart < right.TextStart;
                    });
            }
            for (u32 index = 0; index < clusterCount; index++)
            {
                outText->LogicalClusters[index] = index;
            }
            if (clusterCount > 1)
            {
                std::sort(outText->LogicalClusters, outText->LogicalClusters + clusterCount,
                    [outText](u32 a, u32 b)
                    {
                        const Text::ShapedCluster& left = outText->Clusters[a];
                        const Text::ShapedCluster& right = outText->Clusters[b];
                        return left.TextStart < right.TextStart
                               || (left.TextStart == right.TextStart && left.TextLength < right.TextLength);
                    });
            }

            if (hasRtl)
            {
                for (u32 position = 0; position <= request.Length; ++position)
                {
                    CGFloat secondary = 0.0;
                    outText->CaretOffsets[position] = (f32)CTLineGetOffsetForStringIndex(line, position, &secondary);
                }
            }
            else
            {
                u32 filled = 0;
                f32 cursorX = 0.0f;
                for (u32 i = 0; i < clusterCount; ++i)
                {
                    const Text::ShapedCluster& cluster = outText->Clusters[outText->LogicalClusters[i]];
                    if (cluster.TextLength == 0 || cluster.TextStart >= request.Length) continue;
                    while (filled < cluster.TextStart) outText->CaretOffsets[filled++] = cursorX;
                    const u32 end = min(request.Length, cluster.TextStart + (u32)cluster.TextLength);
                    const u32 span = end - cluster.TextStart;
                    if (filled <= cluster.TextStart)
                    {
                        outText->CaretOffsets[cluster.TextStart] = cluster.X;
                        for (u32 k = 1; k < span; ++k)
                        {
                            outText->CaretOffsets[cluster.TextStart + k] = cluster.X + cluster.Advance * ((f32)k / (f32)span);
                        }
                        filled = end;
                    }
                    cursorX = cluster.X + cluster.Advance;
                }
                while (filled < request.Length) outText->CaretOffsets[filled++] = cursorX;
                outText->CaretOffsets[request.Length] = request.Length > 0 ? outText->Width : 0.0f;
            }

            for (u32 index = 0; index < request.Length;)
            {
                if (request.Text[index] < 0x80 && (index + 1 >= request.Length || request.Text[index + 1] < 0x80))
                {
                    index++;
                    continue;
                }

                const u32 clusterLength = Emoji::MatchEmojiCluster(request.Text, request.Length, index);
                if (clusterLength)
                {
                    for (u32 unit = 1; unit < clusterLength; ++unit)
                    {
                        outText->CaretOffsets[index + unit] = outText->CaretOffsets[index];
                    }
                    index += clusterLength;
                    continue;
                }

                u32 codepoint = 0;
                u32 units = 0;
                Emoji::DecodeUtf16(request.Text, request.Length, index, &codepoint, &units);
                (void)codepoint;
                if (units == 0) units = 1;
                if (units == 2)
                {
                    outText->CaretOffsets[index + 1] = outText->CaretOffsets[index];
                }
                index += units;
            }
            return true;
        }

        bool ShapeCoreText(const Text::ShapeRequest& request, SArena* arena, Text::ShapedText* outText)
        {
            // The shaped text stays in the arena; a failure gives back what it took.
            const SArenaMark start = SArena_Mark(arena);
            const FontCacheEntry* baseFont = nullptr;
            CoreTextShapedOwner* owner = CreateCoreTextOwner(request, &baseFont);
            if (!owner) return false;
            if (!PopulateCoreTextShape(request, owner->String, owner->Line, baseFont, arena, outText))
            {
                ReleaseCoreTextOwner(owner);
                SArena_PopTo(start);
                *outText = {};
                return false;
            }
            outText->BackendOwner = owner;
            outText->OwnsBackendOwner = true;
            return true;
        }
    }

    namespace Text::Backend
    {
        bool Shape(const ShapeRequest& request, SArena* arena, ShapedText* outText)
        {
            @autoreleasepool
            {
                return ShapeCoreText(request, arena, outText);
            }
        }

        void RetainOwner(void* owner) { RetainCoreTextOwner((CoreTextShapedOwner*)owner); }
        void ReleaseOwner(void* owner) { ReleaseCoreTextOwner((CoreTextShapedOwner*)owner); }
        u16 PhysicalSize64(const ShapedRun& run) { return PhysicalSize64ForLogicalSize(run.FontSize); }
        u32 MonochromeShading(bool) { return LoopUIShadingTypeGlyphGrayscale; }
    }

    void InitializeTextResources(SArena* permanentArena)
    {
        @autoreleasepool
        {
            g_textState = SArena_PushAndZeroStruct(permanentArena, TextState);

            GlyphAtlas::Initialize(permanentArena);
        }
    }

    void ReleaseTextResources()
    {
        @autoreleasepool
        {
            if (!g_textState) return;
            LoopUIMetalOwner* owner = MetalOwner();
            Text::ClearCache();
            for (u32 index = 0; index < g_textState->FontCount; ++index)
            {
                ReleaseFontEntry(&g_textState->Fonts[index]);
            }
            g_textState->FontCount = 0;
            ClearPhysicalFontCache();
            ReleaseRasterScratch(&g_textState->GrayScratch);
            ReleaseRasterScratch(&g_textState->ColorScratch);
            for (u32 index = g_textState->RegisteredFontCount; index > 0; --index)
            {
                CGFontRef font = (CGFontRef)g_textState->RegisteredFonts[index - 1];
                CFErrorRef error = nullptr;
                CTFontManagerUnregisterGraphicsFont(font, &error);
                if (error) CFRelease(error);
                CGFontRelease(font);
                g_textState->RegisteredFonts[index - 1] = nullptr;
            }
            g_textState->RegisteredFontCount = 0;
            [owner.RegisteredFontData removeAllObjects];
            GlyphAtlas::Shutdown();
            for (u32 index = 0; index < c_maxFramesInFlight; ++index)
            {
                MetalReleaseObject(&g_textState->StagingBuffers[index]);
            }
            g_textState = nullptr;
        }
    }

    void PrepareTextFrame()
    {
        if (g_textState)
        {
            g_textState->StagingSlot = (g_textState->StagingSlot + 1) % c_maxFramesInFlight;
            g_textState->StagingUsed = 0;
        }
        GlyphAtlas::BeginFrame(g_frameState->FrameArena, g_frameState->DpiScale);
    }

    bool RegisterFontData(const void* fontData, u32 fontDataSize)
    {
        @autoreleasepool
        {
            if (!g_rendererState || !g_textState || !fontData || fontDataSize == 0) return false;
            LoopUIMetalOwner* owner = MetalOwner();
            if (g_textState->RegisteredFontCount >= c_maxRegisteredFonts)
            {
                Log::Error("Metal renderer: too many registered in-memory font files");
                return false;
            }

            NSData* data = [NSData dataWithBytes:fontData length:fontDataSize];
            CGFontRef candidates[c_maxRegisteredFonts] = {};
            u32 candidateCount = 0;
            CFArrayRef descriptors = CTFontManagerCreateFontDescriptorsFromData((__bridge CFDataRef)data);
            if (descriptors)
            {
                const CFIndex descriptorCount = CFArrayGetCount(descriptors);
                const u32 remainingCapacity = c_maxRegisteredFonts - g_textState->RegisteredFontCount;
                if (descriptorCount > (CFIndex)remainingCapacity)
                {
                    CFRelease(descriptors);
                    Log::Error("Metal renderer: in-memory font collection exceeds the registered-face limit");
                    return false;
                }
                for (CFIndex index = 0; index < descriptorCount && candidateCount < c_maxRegisteredFonts; ++index)
                {
                    CFTypeRef value = CFArrayGetValueAtIndex(descriptors, index);
                    if (!value || CFGetTypeID(value) != CTFontDescriptorGetTypeID()) continue;
                    CTFontRef font = CTFontCreateWithFontDescriptor((CTFontDescriptorRef)value, 0.0, nullptr);
                    if (!font) continue;
                    CGFontRef graphicsFont = CTFontCopyGraphicsFont(font, nullptr);
                    CFRelease(font);
                    if (graphicsFont) candidates[candidateCount++] = graphicsFont;
                }
                CFRelease(descriptors);
            }

            if (candidateCount == 0)
            {
                CGDataProviderRef provider = CGDataProviderCreateWithCFData((__bridge CFDataRef)data);
                if (provider)
                {
                    candidates[0] = CGFontCreateWithDataProvider(provider);
                    CGDataProviderRelease(provider);
                    candidateCount = candidates[0] ? 1 : 0;
                }
            }
            if (candidateCount == 0)
            {
                Log::Error("Metal renderer: in-memory font data contains no usable font faces");
                return false;
            }
            if (g_textState->RegisteredFontCount + candidateCount > c_maxRegisteredFonts)
            {
                for (u32 index = 0; index < candidateCount; ++index) CGFontRelease(candidates[index]);
                Log::Error("Metal renderer: too many registered in-memory font faces");
                return false;
            }

            u32 registeredCount = 0;
            for (; registeredCount < candidateCount; ++registeredCount)
            {
                CFErrorRef error = nullptr;
                if (!CTFontManagerRegisterGraphicsFont(candidates[registeredCount], &error))
                {
                    CFStringRef description = error ? CFErrorCopyDescription(error) : nullptr;
                    NSString* text = description ? (__bridge NSString*)description : nil;
                    Log::Error("Metal renderer: in-memory font registration failed%s%s", text ? ": " : "", text ? text.UTF8String : "");
                    if (description) CFRelease(description);
                    if (error) CFRelease(error);
                    break;
                }
                if (error) CFRelease(error);
            }
            if (registeredCount != candidateCount)
            {
                for (u32 index = 0; index < registeredCount; ++index)
                {
                    CFErrorRef rollbackError = nullptr;
                    CTFontManagerUnregisterGraphicsFont(candidates[index], &rollbackError);
                    if (rollbackError) CFRelease(rollbackError);
                }
                for (u32 index = 0; index < candidateCount; ++index) CGFontRelease(candidates[index]);
                return false;
            }

            for (u32 index = 0; index < candidateCount; ++index)
            {
                g_textState->RegisteredFonts[g_textState->RegisteredFontCount++] = (void*)candidates[index];
            }
            [owner.RegisteredFontData addObject:data];

            Text::ClearCache();
            for (u32 index = 0; index < g_textState->FontCount; ++index)
            {
                ReleaseFontEntry(&g_textState->Fonts[index]);
            }
            g_textState->FontCount = 0;
            ClearPhysicalFontCache();
            return true;
        }
    }

    namespace
    {
        bool EncodeIconGlyph(Icons::Icon icon, Icons::Symbol* outSymbol, SChar characters[2], u32* outLength)
        {
            const Icons::Symbol symbol = Icons::Resolve(icon);
            if (symbol.Kind == Icons::SymbolKind::None) return false;
            *outSymbol = symbol;
            if (symbol.Kind == Icons::SymbolKind::GlyphInFamily)
            {
                if (!symbol.Glyph.Family || symbol.Glyph.Codepoint == 0 || symbol.Glyph.Codepoint > 0x10FFFF) return false;
                *outLength = SChar_EncodeUtf16(symbol.Glyph.Codepoint, characters);
            }
            else if (symbol.Kind != Icons::SymbolKind::NamedSystemSymbol)
            {
                return false;
            }
            return true;
        }
    }

    FontMetrics MeasureFontMetrics(const SChar* fontFamily, u16 fontSize, u16 styleFlags)
    {
        return GetFont(fontFamily, fontSize, styleFlags)->Metrics;
    }

    void DrawIcon(Icons::Icon icon, Rect32 rect, Color color, u16 fontSize, TextAlign alignment)
    {
        @autoreleasepool
        {
            if (DrawImageIcon(icon, rect, color, fontSize, alignment)) return;

            if (!icon || color.A == 0) return;
            Icons::Symbol symbol = {};
            SChar characters[2] = {};
            u32 length = 0;
            if (!EncodeIconGlyph(icon, &symbol, characters, &length)) return;
            const u16 size = TextPolicy::ResolveSize(fontSize);
            u8 horizontal;
            u8 vertical;
            DecomposeTextAlign(alignment, horizontal, vertical);

            if (symbol.Kind == Icons::SymbolKind::NamedSystemSymbol)
            {
                const GlyphAtlas::Entry* entry = GlyphAtlas::AcquireSymbol(symbol.SystemName, PhysicalSize64ForLogicalSize(size));
                if (!entry) return;
                const f32 dpi = g_frameState->DpiScale;
                const f32 width = SymbolContentExtent(entry->Width) / dpi;
                const f32 height = SymbolContentExtent(entry->Height) / dpi;
                f32 x = (f32)rect.Left;
                f32 y = (f32)rect.Top;
                if (horizontal == 1) x = rect.Left + ((f32)(rect.Right - rect.Left) - width) * 0.5f;
                else if (horizontal == 2) x = rect.Right - width;
                if (vertical == 1) y = rect.Top + ((f32)(rect.Bottom - rect.Top) - height) * 0.5f;
                else if (vertical == 2) y = rect.Bottom - height;
                const f32 padding = (f32)c_symbolPadding / dpi;
                RecordSystemSymbol(entry, x - padding, y - padding, color);
                return;
            }

            SArenaScope frameArena(g_frameState->FrameArena);
            const Text::ShapeRequest request = {
                characters,
                length,
                symbol.Glyph.Family,
                size,
                TextStyle_None,
                nullptr,
                0,
            };
            Text::ShapedText shaped = {};
            if (!Text::Shape(request, frameArena, &shaped))
            {
                return;
            }
            CoreTextShapedOwner* owner = (CoreTextShapedOwner*)shaped.BackendOwner;
            if (!owner || !owner->Line)
            {
                Text::Release(&shaped);
                return;
            }
            CGRect inkBounds = CTLineGetBoundsWithOptions(owner->Line, kCTLineBoundsUseGlyphPathBounds);
            f32 originX = (f32)rect.Left;
            if (horizontal == 1)
            {
                originX =
                    rect.Left + (f32)(rect.Right - rect.Left) * 0.5f - (f32)(CGRectGetMinX(inkBounds) + CGRectGetMaxX(inkBounds)) * 0.5f;
            }
            else if (horizontal == 2)
            {
                originX = rect.Right - (f32)CGRectGetMaxX(inkBounds);
            }
            const f32 baselineY =
                TextPolicy::ResolveIconBaselineY(rect, GetFont(symbol.Glyph.Family, size, TextStyle_None)->Metrics, vertical);
            Text::Draw(&shaped, characters, originX, baselineY, color);
            Text::Release(&shaped);
        }
    }

    InlineMetrics MeasureIcon(Icons::Icon icon, u16 fontSize)
    {
        @autoreleasepool
        {
            InlineMetrics imageMetrics = {};
            if (MeasureImageIcon(icon, fontSize, &imageMetrics)) return imageMetrics;

            if (!icon) return {};
            Icons::Symbol symbol = {};
            SChar characters[2] = {};
            u32 length = 0;
            if (!EncodeIconGlyph(icon, &symbol, characters, &length)) return {};
            const u16 size = TextPolicy::ResolveSize(fontSize);
            const FontMetrics strut = StrutMetrics(size);

            Size16 natural = {};
            FontMetrics contentFace = strut;
            if (symbol.Kind == Icons::SymbolKind::NamedSystemSymbol)
            {
                GlyphAtlas::Metrics metrics = {};
                if (!GlyphAtlas::GetSymbolMetrics(symbol.SystemName, PhysicalSize64ForLogicalSize(size), &metrics)) return {};
                const f32 dpi = g_frameState->DpiScale;
                natural.Width = TextPolicy::SaturateDimension(SymbolContentExtent(metrics.Width) / dpi);
                natural.Height = TextPolicy::SaturateDimension(SymbolContentExtent(metrics.Height) / dpi);
            }
            else
            {
                natural = MeasureString(characters, length, symbol.Glyph.Family, size, TextStyle_None);
                contentFace = GetFont(symbol.Glyph.Family, size, TextStyle_None)->Metrics;
            }

            return TextPolicy::ResolveIconBox(natural, contentFace, strut);
        }
    }

    namespace GlyphAtlas::Backend
    {
        // A plot evicted this frame can still be read by a command buffer that has not
        // retired, so the atlas must hold a plot back for at least the in-flight depth.
        static_assert(c_maxFramesInFlight <= GlyphAtlas::c_plotEvictionGraceFrames,
            "GlyphAtlas::c_plotEvictionGraceFrames must cover the renderer's frames in flight");

        TexelFormat MonochromePageFormat() { return TexelFormat::R8; }

        void* CreatePage(TexelFormat format, u16 dimension)
        {
            @autoreleasepool
            {
                const bool isColor = format == TexelFormat::BGRA8;
                const MTLPixelFormat pixelFormat = isColor ? MTLPixelFormatBGRA8Unorm : MTLPixelFormatR8Unorm;
                MTLTextureDescriptor* descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:pixelFormat
                                                                                                      width:dimension
                                                                                                     height:dimension
                                                                                                  mipmapped:NO];
                descriptor.storageMode = MTLStorageModePrivate;
                descriptor.usage = MTLTextureUsageShaderRead;
                id<MTLTexture> texture = [MetalOwner().Device newTextureWithDescriptor:descriptor];
                if (!texture)
                {
                    Log::Error("Metal renderer: glyph atlas page allocation failed");
                    return nullptr;
                }
                texture.label = isColor ? @"LoopUI color glyph page" : @"LoopUI grayscale glyph page";
                return MetalRetainObject(texture);
            }
        }

        void DestroyPage(void** page) { MetalReleaseObject(page); }

        // Metal refuses a blit once the render encoder is live. The frame protocol closes the
        // atlas before that happens, so this returning false means the protocol was violated.
        bool BeginUploads()
        {
            LoopUIMetalOwner* owner = MetalOwner();
            return owner && owner.CommandBuffer != nil && owner.RenderEncoder == nil;
        }

        void EndUploads() {}

        bool UploadPage(void* page, u16 x, u16 y, u16 width, u16 height, const u8* pixels, u32 bytesPerRow)
        {
            if (!page || !pixels || width == 0 || height == 0) return false;
            if (!g_textState) return false;

            @autoreleasepool
            {
                LoopUIMetalOwner* owner = MetalOwner();
                const u32 stagingBytesPerRow = (bytesPerRow + c_blitRowAlignment - 1) & ~(c_blitRowAlignment - 1);
                const u32 byteCount = stagingBytesPerRow * height;

                id<MTLBuffer> staging = nil;
                u32 offset = 0;
                if (byteCount <= c_stagingBufferBytes)
                {
                    void** slot = &g_textState->StagingBuffers[g_textState->StagingSlot];
                    if (!*slot)
                    {
                        id<MTLBuffer> created = [owner.Device newBufferWithLength:c_stagingBufferBytes
                                                                          options:MTLResourceStorageModeShared];
                        if (!created) return false;
                        created.label = @"LoopUI glyph atlas staging";
                        *slot = MetalRetainObject(created);
                    }
                    if (g_textState->StagingUsed + byteCount <= c_stagingBufferBytes)
                    {
                        staging = (__bridge id<MTLBuffer>)*slot;
                        offset = g_textState->StagingUsed;
                        g_textState->StagingUsed += byteCount;
                    }
                }

                if (!staging)
                {
                    staging = [owner.Device newBufferWithLength:byteCount options:MTLResourceStorageModeShared];
                    if (!staging) return false;
                    staging.label = @"LoopUI glyph atlas staging (oversize)";
                    offset = 0;
                }

                u8* destination = (u8*)staging.contents + offset;
                for (u32 row = 0; row < height; ++row)
                {
                    memcpy(destination + (size_t)row * stagingBytesPerRow, pixels + (size_t)row * bytesPerRow, bytesPerRow);
                }

                id<MTLCommandBuffer> commandBuffer = owner.CommandBuffer;
                const bool standalone = commandBuffer == nil;
                if (standalone)
                {
                    MTLCommandBufferDescriptor* descriptor = [[MTLCommandBufferDescriptor alloc] init];
                    descriptor.retainedReferences = YES;
                    commandBuffer = [owner.CommandQueue commandBufferWithDescriptor:descriptor];
                }
                if (!commandBuffer || owner.RenderEncoder) return false;

                id<MTLBlitCommandEncoder> blit = standalone ? [commandBuffer blitCommandEncoder] : owner.UploadEncoder;
                if (!blit && !standalone)
                {
                    blit = [commandBuffer blitCommandEncoder];
                    if (blit)
                    {
                        blit.label = @"LoopUI glyph atlas uploads";
                        owner.UploadEncoder = blit;
                    }
                }
                if (!blit) return false;
                if (standalone) blit.label = @"LoopUI glyph atlas upload";
                [blit copyFromBuffer:staging
                           sourceOffset:offset
                      sourceBytesPerRow:stagingBytesPerRow
                    sourceBytesPerImage:(size_t)stagingBytesPerRow * height
                             sourceSize:MTLSizeMake(width, height, 1)
                              toTexture:(__bridge id<MTLTexture>)page
                       destinationSlice:0
                       destinationLevel:0
                      destinationOrigin:MTLOriginMake(x, y, 0)];
                if (standalone)
                {
                    [blit endEncoding];
                    [commandBuffer commit];
                }
                return true;
            }
        }

        bool RasterizeGlyph(const GlyphRequest& request, SArena* arena, Raster* outRaster)
        {
            CTFontRef logicalFont = (CTFontRef)request.FontHandle;
            if (!logicalFont || !arena || !outRaster) return false;

            bool ownedFont = false;
            CTFontRef font = GetPhysicalFont(logicalFont, request.FontId, request.PhysicalSize64, &ownedFont);
            if (!font) return false;

            CGGlyph glyph = (CGGlyph)request.GlyphIndex;
            CGRect bounds = CTFontGetBoundingRectsForGlyphs(font, kCTFontOrientationHorizontal, &glyph, nullptr, 1);
            const GlyphBox box = ComputeGlyphBox(bounds, request.PhaseX, request.PhaseY);
            // The atlas can't hold a glyph larger than a page: refuse it before allocating its pixels.
            if (box.Width > GlyphAtlas::c_pageDimension || box.Height > GlyphAtlas::c_pageDimension
                || !EnsureRasterScratch(&g_textState->GrayScratch, box.Width, box.Height, false))
            {
                if (ownedFont) CFRelease(font);
                return false;
            }

            RasterScratch& scratch = g_textState->GrayScratch;
            memset(scratch.Pixels, 0, (size_t)scratch.Stride * box.Height);
            const CGPoint position = { (CGFloat)(-box.Left + box.PhaseX),
                (CGFloat)((i32)(scratch.Height - box.Height) + box.BottomOffset - box.PhaseY) };
            CTFontDrawGlyphs(font, &glyph, &position, 1, scratch.Context);
            if (ownedFont) CFRelease(font);

            *outRaster = {};
            outRaster->Pixels = CopyScratchRows(scratch, arena, box.Width, box.Height);
            outRaster->Width = (u16)box.Width;
            outRaster->Height = (u16)box.Height;
            outRaster->OffsetX = (i16)box.Left;
            outRaster->OffsetY = (i16)box.TopOffset;
            return true;
        }

        bool RasterizeCluster(const ClusterRequest& request, SArena* arena, Raster* outRaster)
        {
            CTFontRef logicalFont = (CTFontRef)request.FontHandle;
            if (!logicalFont || !request.Units || request.UnitCount == 0 || request.UnitCount > Emoji::c_maxEmojiClusterUnits || !arena
                || !outRaster)
                return false;

            bool ownedFont = false;
            CTFontRef physicalFont = GetPhysicalFont(logicalFont, request.FontId, request.PhysicalSize64, &ownedFont);
            if (!physicalFont) return false;

            CFStringRef string = CFStringCreateWithCharacters(kCFAllocatorDefault, (const UniChar*)request.Units, request.UnitCount);
            const void* keys[] = { kCTFontAttributeName, kCTForegroundColorFromContextAttributeName };
            const void* values[] = { physicalFont, kCFBooleanTrue };
            CFDictionaryRef attributes =
                CFDictionaryCreate(kCFAllocatorDefault, keys, values, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
            CFAttributedStringRef attributed = CFAttributedStringCreate(kCFAllocatorDefault, string, attributes);
            CTLineRef line = CTLineCreateWithAttributedString(attributed);

            CGFloat ascent = 0.0;
            CGFloat descent = 0.0;
            CGFloat leading = 0.0;
            const CGFloat advance = CTLineGetTypographicBounds(line, &ascent, &descent, &leading);
            CGRect bounds = CTLineGetBoundsWithOptions(line, kCTLineBoundsUseGlyphPathBounds);
            if (CGRectIsEmpty(bounds))
            {
                bounds = CGRectMake(0.0, -descent, advance, ascent + descent);
            }

            const GlyphBox box = ComputeGlyphBox(bounds, request.PhaseX, request.PhaseY);
            const bool ready = box.Width <= GlyphAtlas::c_pageDimension && box.Height <= GlyphAtlas::c_pageDimension
                               && EnsureRasterScratch(&g_textState->ColorScratch, box.Width, box.Height, true);

            u8* pixels = nullptr;
            if (ready)
            {
                RasterScratch& scratch = g_textState->ColorScratch;
                memset(scratch.Pixels, 0, (size_t)scratch.Stride * box.Height);
                CGContextSetTextPosition(scratch.Context, (CGFloat)(-box.Left + box.PhaseX),
                    (CGFloat)((i32)(scratch.Height - box.Height) + box.BottomOffset - box.PhaseY));
                CTLineDraw(line, scratch.Context);
                pixels = CopyScratchRows(scratch, arena, box.Width * 4, box.Height);
            }

            CFRelease(line);
            CFRelease(attributed);
            CFRelease(attributes);
            CFRelease(string);
            if (ownedFont) CFRelease(physicalFont);
            if (!pixels) return false;

            *outRaster = {};
            outRaster->Pixels = pixels;
            outRaster->Width = (u16)box.Width;
            outRaster->Height = (u16)box.Height;
            outRaster->OffsetX = (i16)box.Left;
            outRaster->OffsetY = (i16)box.TopOffset;
            outRaster->IsColor = true;
            return true;
        }

        bool RasterizeSymbol(const SymbolRequest& request, SArena* arena, Raster* outRaster)
        {
            if (!request.Name || request.Name[0] == u'\0' || !arena || !outRaster) return false;

            @autoreleasepool
            {
                const u32 nameLength = (u32)SStr_Length(request.Name);
                const f32 physicalSize = (f32)request.PhysicalSize64 / 64.0f;
                NSString* name = StringFromSChars(request.Name, nameLength);
                NSImage* image = [NSImage imageWithSystemSymbolName:name accessibilityDescription:nil];
                if (image)
                {
                    NSImageSymbolConfiguration* configuration =
                        [NSImageSymbolConfiguration configurationWithPointSize:physicalSize
                                                                        weight:NSFontWeightRegular
                                                                         scale:NSImageSymbolScaleMedium];
                    image = [image imageWithSymbolConfiguration:configuration];
                }
                if (!image)
                {
                    Log::Error("Metal renderer: SF Symbol '%s' is unavailable", name.UTF8String);
                    return false;
                }

                const NSSize imageSize = image.size;
                const u32 contentWidth = (u32)ceil(std::max<CGFloat>(1.0, imageSize.width));
                const u32 contentHeight = (u32)ceil(std::max<CGFloat>(1.0, imageSize.height));
                if (contentWidth == 0 || contentHeight == 0 || contentWidth > GlyphAtlas::c_pageDimension - 2u * c_symbolPadding
                    || contentHeight > GlyphAtlas::c_pageDimension - 2u * c_symbolPadding)
                {
                    return false;
                }
                if (!EnsureRasterScratch(&g_textState->ColorScratch, contentWidth, contentHeight, true)) return false;

                RasterScratch& scratch = g_textState->ColorScratch;
                memset(scratch.Pixels, 0, (size_t)scratch.Stride * contentHeight);

                CGContextSaveGState(scratch.Context);
                NSGraphicsContext* nsContext = [NSGraphicsContext graphicsContextWithCGContext:scratch.Context flipped:NO];
                if (nsContext)
                {
                    [NSGraphicsContext saveGraphicsState];
                    [NSGraphicsContext setCurrentContext:nsContext];
                    [image drawInRect:NSMakeRect(0.0, (CGFloat)(scratch.Height - contentHeight), imageSize.width, imageSize.height)
                             fromRect:NSZeroRect
                            operation:NSCompositingOperationSourceOver
                             fraction:1.0];
                    [NSGraphicsContext restoreGraphicsState];
                }
                CGContextRestoreGState(scratch.Context);
                if (!nsContext) return false;

                const u32 width = contentWidth + 2u * c_symbolPadding;
                const u32 height = contentHeight + 2u * c_symbolPadding;
                u8* pixels = (u8*)SArena_Alloc(arena, (size_t)width * height, 16);
                memset(pixels, 0, (size_t)width * height);
                for (u32 row = 0; row < contentHeight; ++row)
                {
                    const u8* src = scratch.Pixels + (size_t)row * scratch.Stride;
                    u8* dst = pixels + (size_t)(row + c_symbolPadding) * width + c_symbolPadding;
                    for (u32 col = 0; col < contentWidth; ++col) dst[col] = src[col * 4 + 3];
                }

                *outRaster = {};
                outRaster->Pixels = pixels;
                outRaster->Width = (u16)width;
                outRaster->Height = (u16)height;
                return true;
            }
        }
    }
}
