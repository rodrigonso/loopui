#include "loopui/pch_platform.h"
#include "loopui/core/emoji.h"
#include "loopui/core/perf.h"
#include "loopui/platform/icons/icons_internal.h"
#include "loopui/platform/renderer/renderer.h"
#include "loopui/platform/renderer/text_cache_internal.h"
#include "loopui/platform/renderer/glyph_atlas.h"
#include "loopui/platform/renderer/metal/metal_renderer.h"
#include "loopui/platform/renderer/text_policy.h"
#include "loopui/platform/renderer/text_shaper.h"
#include "loopui/platform/text/text.h"

namespace Renderer
{
    namespace
    {
        static_assert(sizeof(SChar) == sizeof(UniChar));

        constexpr u32 c_maxCachedFonts = 64;
        constexpr u32 c_maxRegisteredFonts = 32;
        constexpr size_t c_shapeCacheBudget = 4u * 1024u * 1024u;
        constexpr u32 c_shapeCacheCapacity = 1024;
        constexpr u32 c_shapeCacheIndexCapacity = c_shapeCacheCapacity * 2;

        // One staging buffer per frame in flight: a buffer written this frame is read by a
        // blit that has not retired, so reusing it before then would corrupt the upload.
        constexpr u32 c_stagingBufferBytes = 1u << 20;
        constexpr u32 c_blitRowAlignment = 256;

        struct FontCacheEntry
        {
            SChar Family[MAX_FONT_FAMILY_NAME] = {};
            u16 Size = 0;
            u16 StyleFlags = 0;
            void* FontHandle = nullptr;
            f32 CharacterWidth = 0.0f;
            f32 LineHeight = 0.0f;
            f32 Ascent = 0.0f;
            f32 Descent = 0.0f;
            f32 CapHeight = 0.0f;
            f32 UnderlineOffset = 0.0f;
            f32 UnderlineThickness = 0.0f;
            f32 StrikethroughOffset = 0.0f;
            f32 StrikethroughThickness = 0.0f;
        };

        struct CachedShape
        {
            Text::Internal::ShapeCacheKey Key = {};
            Text::ShapedText Shaped = {};
        };

        struct ShapeCache
        {
            SArena Arena = {};
            CachedShape Entries[c_shapeCacheCapacity] = {};
            Text::Internal::FixedHashIndex<c_shapeCacheIndexCapacity> Index = {};
            u32 Count = 0;
        };

        struct TextState
        {
            FontCacheEntry Fonts[c_maxCachedFonts] = {};
            u32 FontCount = 0;
            ShapeCache Shapes = {};
            void* StagingBuffers[c_maxFramesInFlight] = {};
            u32 StagingSlot = 0;
            u32 StagingUsed = 0;
            void* RegisteredFonts[c_maxRegisteredFonts] = {};
            u32 RegisteredFontCount = 0;
        };
        static_assert(std::is_trivially_destructible_v<TextState>);

        TextState* g_textState = nullptr;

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
            entry->Ascent = (f32)CTFontGetAscent(font);
            entry->Descent = (f32)CTFontGetDescent(font);
            entry->LineHeight = entry->Ascent + entry->Descent + max(0.0f, (f32)CTFontGetLeading(font));
            entry->CapHeight = (f32)CTFontGetCapHeight(font);
            entry->UnderlineOffset = -(f32)CTFontGetUnderlinePosition(font);
            entry->UnderlineThickness = max(1.0f, (f32)CTFontGetUnderlineThickness(font));
            entry->StrikethroughOffset = -(f32)CTFontGetXHeight(font) * 0.5f;
            entry->StrikethroughThickness = entry->UnderlineThickness;

            UniChar character = u'M';
            CGGlyph glyph = 0;
            if (CTFontGetGlyphsForCharacters(font, &character, &glyph, 1))
            {
                CGSize advance = {};
                CTFontGetAdvancesForGlyphs(font, kCTFontOrientationHorizontal, &glyph, &advance, 1);
                entry->CharacterWidth = (f32)advance.width;
            }
            return entry;
        }

        u16 PhysicalSize64ForFont(CTFontRef font)
        {
            const f32 physical = (f32)CTFontGetSize(font) * (g_frameState ? g_frameState->DpiScale : 1.0f);
            return (u16)min(65535u, (u32)lroundf(physical * 64.0f));
        }

        u16 PhysicalSize64ForLogicalSize(u16 logicalSize)
        {
            const f32 physical = (f32)logicalSize * (g_frameState ? g_frameState->DpiScale : 1.0f);
            return (u16)min(65535u, (u32)lroundf(physical * 64.0f));
        }

        GlyphAtlas::Placement ResolvePlacement(f32 logicalX, f32 logicalY)
        {
            f32 transformedX;
            f32 transformedY;
            TransformPoint(logicalX, logicalY, g_frameState->CurrentTransform, transformedX, transformedY);
            const f32 dpi = g_frameState->DpiScale;
            return GlyphAtlas::ResolvePlacement(transformedX * dpi, transformedY * dpi);
        }

        CGContextRef CreateTopDownGrayscaleContext(void* pixels, u32 width, u32 height, u32 stride)
        {
            CGColorSpaceRef colorSpace = CGColorSpaceCreateDeviceGray();
            CGContextRef context = CGBitmapContextCreate(pixels, width, height, 8, stride, colorSpace, kCGImageAlphaNone);
            CGColorSpaceRelease(colorSpace);
            if (!context) return nullptr;
            // Bitmap row zero is uploaded as the atlas top. CoreText receives
            // the bottom-origin baseline calculated by the rasterizer.
            CGContextSetTextMatrix(context, CGAffineTransformIdentity);
            CGContextSetAllowsAntialiasing(context, true);
            CGContextSetShouldAntialias(context, true);
            CGContextSetAllowsFontSmoothing(context, false);
            CGContextSetShouldSmoothFonts(context, false);
            CGContextSetGrayFillColor(context, 1.0, 1.0);
            return context;
        }

        CGContextRef CreateTopDownColorContext(void* pixels, u32 width, u32 height, u32 stride)
        {
            CGColorSpaceRef colorSpace = CGColorSpaceCreateDeviceRGB();
            CGContextRef context = CGBitmapContextCreate(pixels, width, height, 8, stride, colorSpace,
                kCGBitmapByteOrder32Little | kCGImageAlphaPremultipliedFirst);
            CGColorSpaceRelease(colorSpace);
            if (!context) return nullptr;
            // Keep the bitmap's native row order and use y-up CoreText baselines.
            CGContextSetTextMatrix(context, CGAffineTransformIdentity);
            CGContextSetAllowsAntialiasing(context, true);
            CGContextSetShouldAntialias(context, true);
            CGContextSetAllowsFontSmoothing(context, false);
            CGContextSetShouldSmoothFonts(context, false);
            CGContextSetRGBFillColor(context, 1.0, 1.0, 1.0, 1.0);
            return context;
        }

        static_assert(GlyphAtlas::c_pageDimension == LoopUIGlyphAtlasDimension);

        void PushAtlasEntry(const GlyphAtlas::Entry* entry, f32 positionX, f32 positionY, u32 packedColor, bool cpuCull)
        {
            if (!entry) return;
            const u32 flags = entry->IsColor ? (u32)LoopUIShadingTypeColorGlyph : (u32)LoopUIShadingTypeGlyphGrayscale;
            DrawListPushGlyph(entry->PageHandle, positionX, positionY, entry->X, entry->Y, entry->Width, entry->Height, packedColor, flags, cpuCull);
        }

        void DrawGlyph(CTFontRef font, u64 fontId, u16 glyphIndex, u16 physicalSize64, GlyphAtlas::GlyphRecordId recordId, f32 logicalX,
            f32 logicalBaselineY, u32 packedColor, bool cpuCull)
        {
            const GlyphAtlas::Placement placement = ResolvePlacement(logicalX, logicalBaselineY);
            const GlyphAtlas::Entry* entry =
                recordId != GlyphAtlas::InvalidGlyphRecord ? GlyphAtlas::AcquireGlyph(recordId, font, placement) : nullptr;
            if (!entry && recordId == GlyphAtlas::InvalidGlyphRecord)
            {
                entry = GlyphAtlas::AcquireGlyph(fontId, font, glyphIndex, physicalSize64, placement);
            }
            if (!entry) return;
            PushAtlasEntry(
                entry, (f32)(placement.BaselineX + entry->OffsetX), (f32)(placement.BaselineY + entry->OffsetY), packedColor, cpuCull);
        }

        void DrawColorCluster(const SChar* characters, u32 length, CTFontRef font, u64 fontHash, f32 logicalX, f32 logicalBaselineY,
            u32 packedColor, bool cpuCull)
        {
            const GlyphAtlas::Placement placement = ResolvePlacement(logicalX, logicalBaselineY);
            const GlyphAtlas::Entry* entry =
                GlyphAtlas::AcquireCluster(fontHash, font, characters, length, PhysicalSize64ForFont(font), placement);
            if (!entry) return;
            PushAtlasEntry(
                entry, (f32)(placement.BaselineX + entry->OffsetX), (f32)(placement.BaselineY + entry->OffsetY), packedColor, cpuCull);
        }

        CGImageRef CopySystemSymbolImageOnMainThread(NSString* name, f32 physicalSize)
        {
            __block CGImageRef result = nullptr;
            void (^acquireImage)() = ^{
                @autoreleasepool
                {
                    NSImage* image = [NSImage imageWithSystemSymbolName:name accessibilityDescription:nil];
                    if (!image) return;
                    NSImageSymbolConfiguration* configuration =
                        [NSImageSymbolConfiguration configurationWithPointSize:physicalSize
                                                                        weight:NSFontWeightRegular
                                                                         scale:NSImageSymbolScaleMedium];
                    image = [image imageWithSymbolConfiguration:configuration];
                    if (!image) return;

                    const NSSize imageSize = image.size;
                    NSRect proposed =
                        NSMakeRect(0.0, 0.0, std::max<CGFloat>(1.0, imageSize.width), std::max<CGFloat>(1.0, imageSize.height));
                    CGImageRef borrowed = [image CGImageForProposedRect:&proposed context:nil hints:nil];
                    if (borrowed) result = CGImageRetain(borrowed);
                }
            };

            if ([NSThread isMainThread]) acquireImage();
            else dispatch_sync(dispatch_get_main_queue(), acquireImage);
            return result;
        }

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
            Color TextColor = {};
            u16 StyleFlags = TextStyle_None;
        };

        ResolvedTextStyle ResolveTextStyle(const Text::ShapeRequest& request, u32 position)
        {
            ResolvedTextStyle result = { request.TextColor, request.StyleFlags };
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
                    result.TextColor = request.Spans[index].TextColor;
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

        CoreTextShapedOwner* CreateCoreTextOwner(const Text::ShapeRequest& request)
        {
            FontCacheEntry* baseFont = GetFont(request.FontFamily, request.FontSize, request.StyleFlags);
            if (!baseFont || !baseFont->FontHandle) return nullptr;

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

                FontCacheEntry* font = GetFont(request.FontFamily, request.FontSize, style.StyleFlags);
                CFAttributedStringSetAttribute(owner->Attributed, CFRangeMake(start, end - start), kCTFontAttributeName, font->FontHandle);
                start = end;
            }

            owner->Line = CTLineCreateWithAttributedString(owner->Attributed);
            if (!owner->Line)
            {
                ReleaseCoreTextOwner(owner);
                return nullptr;
            }
            return owner;
        }

        CFRange ComposedRangeForIndex(CFStringRef string, u32 length, CFIndex index)
        {
            if (!string || index < 0 || index >= (CFIndex)length) return CFRangeMake(kCFNotFound, 0);
            CFRange range = CFStringGetRangeOfComposedCharactersAtIndex(string, index);
            if (range.location == kCFNotFound || range.length <= 0) return CFRangeMake(index, 1);
            const CFIndex end = std::min<CFIndex>((CFIndex)length, range.location + range.length);
            range.location = std::max<CFIndex>(0, range.location);
            range.length = std::max<CFIndex>(0, end - range.location);
            return range;
        }

        bool PopulateCoreTextShape(const Text::ShapeRequest& request, CFStringRef string, CTLineRef line, CTFontRef baseFont, SArena* arena,
            Text::ShapedText* outText)
        {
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
            outText->PrimaryMetrics = MetricsOfFont(baseFont);
            outText->PrimaryMetrics.Ascent = (f32)ascent;
            outText->PrimaryMetrics.Descent = (f32)descent;
            outText->PrimaryMetrics.Leading = max(0.0f, (f32)leading);
            outText->PrimaryMetrics.LineHeight =
                outText->PrimaryMetrics.Ascent + outText->PrimaryMetrics.Descent + outText->PrimaryMetrics.Leading;
            outText->RasterGeneration = 0;

            for (u32 position = 0; position <= request.Length; ++position)
            {
                CGFloat secondary = 0.0;
                outText->CaretOffsets[position] = (f32)CTLineGetOffsetForStringIndex(line, position, &secondary);
            }

            for (u32 index = 0; index < request.Length;)
            {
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

            const size_t temporaryMark = arena->Used;
            u32 glyphCount = 0;
            u32 clusterCount = 0;
            u32 runCount = 0;
            for (CFIndex nativeRunIndex = 0; nativeRunIndex < nativeRunCount; ++nativeRunIndex)
            {
                CTRunRef nativeRun = (CTRunRef)CFArrayGetValueAtIndex(nativeRuns, nativeRunIndex);
                const CFIndex nativeGlyphCount = CTRunGetGlyphCount(nativeRun);
                if (nativeGlyphCount <= 0) continue;

                const size_t runScratchMark = arena->Used;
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

                const u64 fontId = HashFont(font);
                const FontMetrics metrics = MetricsOfFont(font);
                const bool isColor = IsColorFont(font);
                const bool isRightToLeft = (CTRunGetStatus(nativeRun) & kCTRunStatusRightToLeft) != 0;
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
                    const CFRange composed = ComposedRangeForIndex(string, request.Length, nativeIndices[groupStart]);
                    const CFIndex clusterKey = composed.location;
                    CFIndex groupEnd = groupStart + 1;
                    while (groupEnd < nativeGlyphCount)
                    {
                        const CFRange nextComposed = ComposedRangeForIndex(string, request.Length, nativeIndices[groupEnd]);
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
                                const CFRange nextComposed = ComposedRangeForIndex(string, request.Length, nativeIndices[groupEnd]);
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
                    const bool startsOutputRun = currentOutputRun == UINT16_MAX || style.TextColor != currentStyle.TextColor
                                                 || style.StyleFlags != currentStyle.StyleFlags;
                    if (startsOutputRun)
                    {
                        if (runCount >= UINT16_MAX)
                        {
                            SArena_Restore(arena, temporaryMark);
                            return false;
                        }
                        currentOutputRun = (u16)runCount++;
                        currentStyle = style;
                        Text::ShapedRun& outputRun = outText->Runs[currentOutputRun];
                        outputRun = {};
                        outputRun.FontHandle = font;
                        outputRun.FontId = fontId;
                        outputRun.Metrics = metrics;
                        outputRun.TextColor = style.TextColor;
                        outputRun.GlyphStart = glyphCount;
                        outputRun.FontSize = (f32)CTFontGetSize(font);
                        outputRun.StyleFlags = style.StyleFlags;
                        outputRun.BidiLevel = bidiLevel;
                    }

                    const u32 groupGlyphStart = glyphCount;
                    const u32 groupGlyphCount = (u32)(groupEnd - groupStart);
                    if (groupGlyphCount > UINT16_MAX)
                    {
                        SArena_Restore(arena, temporaryMark);
                        return false;
                    }
                    for (CFIndex glyphIndex = groupStart; glyphIndex < groupEnd; ++glyphIndex)
                    {
                        Text::ShapedGlyph& glyph = outText->Glyphs[glyphCount++];
                        glyph = {};
                        glyph.X = (f32)nativePositions[glyphIndex].x;
                        glyph.Y = (f32)nativePositions[glyphIndex].y;
                        glyph.GlyphIndex = (u16)nativeGlyphs[glyphIndex];
                        glyph.RunIndex = currentOutputRun;
                    }
                    outText->Runs[currentOutputRun].GlyphCount += groupGlyphCount;

                    f32 clusterX = (f32)nativePositions[groupStart].x;
                    for (CFIndex glyphIndex = groupStart + 1; glyphIndex < groupEnd; ++glyphIndex)
                    {
                        clusterX = min(clusterX, (f32)nativePositions[glyphIndex].x);
                    }
                    f32 clusterAdvance = fabsf((f32)CTRunGetTypographicBounds(nativeRun, CFRangeMake(groupStart, groupEnd - groupStart),
                        nullptr, nullptr, nullptr));
                    u16 textLength = 0;
                    if (textStart < request.Length && textEnd > textStart)
                    {
                        const u32 rawTextLength = textEnd - textStart;
                        if (rawTextLength > UINT16_MAX)
                        {
                            SArena_Restore(arena, temporaryMark);
                            return false;
                        }
                        textLength = (u16)rawTextLength;
                        if (clusterAdvance <= 0.0f)
                        {
                            const f32 offsetA = outText->CaretOffsets[textStart];
                            const f32 offsetB = outText->CaretOffsets[textEnd];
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
                SArena_Restore(arena, runScratchMark);
            }

            outText->GlyphCount = glyphCount;
            outText->ClusterCount = clusterCount;
            outText->RunCount = runCount;

            for (u32 clusterIndex = 0; clusterIndex < clusterCount; ++clusterIndex)
            {
                Text::ShapedCluster& cluster = outText->Clusters[clusterIndex];
                bool drawsAsColor = false;
                if (cluster.TextLength > 0 && cluster.TextStart + cluster.TextLength <= request.Length)
                {
                    drawsAsColor = Emoji::MatchEmojiCluster(request.Text, request.Length, cluster.TextStart) == cluster.TextLength;
                }
                if (drawsAsColor) cluster.IsColor = true;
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
            SArena_Restore(arena, temporaryMark);
            return true;
        }

        bool ShapeCoreText(const Text::ShapeRequest& request, SArena* arena, Text::ShapedText* outText)
        {
            Perf::CountText(Perf::Counter::TextShaped);
            const size_t arenaMark = arena->Used;
            CoreTextShapedOwner* owner = CreateCoreTextOwner(request);
            if (!owner) return false;
            if (!PopulateCoreTextShape(request, owner->String, owner->Line, owner->BaseFont, arena, outText))
            {
                ReleaseCoreTextOwner(owner);
                SArena_Restore(arena, arenaMark);
                *outText = {};
                return false;
            }
            outText->BackendOwner = owner;
            outText->OwnsBackendOwner = true;
            return true;
        }

        void BindShapeGlyphRecords(Text::ShapedText* shaped)
        {
            if (!shaped) return;
            const u32 generation = GlyphAtlas::GetGlyphRecordGeneration();
            if (shaped->RasterGeneration == generation) return;

            for (u32 index = 0; index < shaped->GlyphCount; ++index)
            {
                Text::ShapedGlyph& glyph = shaped->Glyphs[index];
                if (glyph.RunIndex >= shaped->RunCount)
                {
                    glyph.RecordId = GlyphAtlas::InvalidGlyphRecord;
                    continue;
                }
                const Text::ShapedRun& run = shaped->Runs[glyph.RunIndex];
                glyph.RecordId =
                    GlyphAtlas::ResolveGlyphRecord(run.FontId, glyph.GlyphIndex, PhysicalSize64ForFont((CTFontRef)run.FontHandle));
            }
            shaped->RasterGeneration = generation;
        }

        bool CloneShape(const Text::ShapedText& source, const Text::ShapeRequest& request, SArena* arena, Text::ShapedText* outText)
        {
            *outText = source;
            outText->Glyphs = source.GlyphCount ? (Text::ShapedGlyph*)SArena_Alloc(arena,
                                                      (size_t)source.GlyphCount * sizeof(Text::ShapedGlyph), alignof(Text::ShapedGlyph))
                                                : nullptr;
            outText->Clusters = source.ClusterCount
                                    ? (Text::ShapedCluster*)SArena_Alloc(arena, (size_t)source.ClusterCount * sizeof(Text::ShapedCluster),
                                          alignof(Text::ShapedCluster))
                                    : nullptr;
            outText->LogicalClusters =
                source.ClusterCount ? (u32*)SArena_Alloc(arena, (size_t)source.ClusterCount * sizeof(u32), alignof(u32)) : nullptr;
            outText->Runs = source.RunCount ? (Text::ShapedRun*)SArena_Alloc(arena, (size_t)source.RunCount * sizeof(Text::ShapedRun),
                                                  alignof(Text::ShapedRun))
                                            : nullptr;
            outText->CaretOffsets =
                source.CaretOffsets ? (f32*)SArena_Alloc(arena, ((size_t)source.TextLength + 1) * sizeof(f32), alignof(f32)) : nullptr;

            if (source.GlyphCount)
            {
                memcpy(outText->Glyphs, source.Glyphs, (size_t)source.GlyphCount * sizeof(Text::ShapedGlyph));
            }
            if (source.ClusterCount)
            {
                memcpy(outText->Clusters, source.Clusters, (size_t)source.ClusterCount * sizeof(Text::ShapedCluster));
                memcpy(outText->LogicalClusters, source.LogicalClusters, (size_t)source.ClusterCount * sizeof(u32));
            }
            if (source.RunCount)
            {
                memcpy(outText->Runs, source.Runs, (size_t)source.RunCount * sizeof(Text::ShapedRun));
            }
            if (source.CaretOffsets)
            {
                memcpy(outText->CaretOffsets, source.CaretOffsets, ((size_t)source.TextLength + 1) * sizeof(f32));
            }

            for (u32 runIndex = 0; runIndex < outText->RunCount; ++runIndex)
            {
                u32 textPosition = 0;
                for (u32 clusterIndex = 0; clusterIndex < outText->ClusterCount; ++clusterIndex)
                {
                    if (outText->Clusters[clusterIndex].RunIndex == runIndex)
                    {
                        textPosition = outText->Clusters[clusterIndex].TextStart;
                        break;
                    }
                }
                outText->Runs[runIndex].TextColor = ResolveTextStyle(request, textPosition).TextColor;
            }

            RetainCoreTextOwner((CoreTextShapedOwner*)source.BackendOwner);
            outText->OwnsBackendOwner = true;
            return true;
        }

        void ClearShapeCache()
        {
            if (!g_textState) return;
            ShapeCache& cache = g_textState->Shapes;
            for (u32 index = 0; index < cache.Count; ++index)
            {
                ReleaseCoreTextOwner((CoreTextShapedOwner*)cache.Entries[index].Shaped.BackendOwner);
            }
            cache.Index.Clear();
            cache.Count = 0;
            if (cache.Arena.Base) SArena_ResetAndDecommit(&cache.Arena);
        }

        bool ShapeCached(const Text::ShapeRequest& request, SArena* arena, Text::ShapedText* outText)
        {
            Text::ShapeRequest normalized = request;
            normalized.FontFamily = TextPolicy::ResolveFamily(request.FontFamily);
            normalized.FontSize = TextPolicy::ResolveSize(request.FontSize);
            if (!normalized.Spans) normalized.SpanCount = 0;

            if (!g_textState) return ShapeCoreText(normalized, arena, outText);

            ShapeCache& cache = g_textState->Shapes;
            const u64 hash = Text::Internal::ShapeRequestHash(normalized, normalized.FontFamily);
            const u32 cachedIndex = cache.Index.Find(hash, [&](u32 entryIndex)
            {
                return Text::Internal::ShapeRequestMatches(
                    cache.Entries[entryIndex].Key, normalized, normalized.FontFamily, hash);
            });
            if (cachedIndex != UINT32_MAX)
            {
                BindShapeGlyphRecords(&cache.Entries[cachedIndex].Shaped);
                return CloneShape(cache.Entries[cachedIndex].Shaped, normalized, arena, outText);
            }

            constexpr size_t perUnit = sizeof(Text::ShapedGlyph) + sizeof(Text::ShapedCluster) + sizeof(u32) + sizeof(Text::ShapedRun)
                                       + sizeof(f32) + sizeof(SChar);
            if (normalized.Length > (c_shapeCacheBudget - 4096) / perUnit)
            {
                return ShapeCoreText(normalized, arena, outText);
            }
            const size_t estimatedBytes =
                (size_t)normalized.Length * perUnit + (size_t)normalized.SpanCount * sizeof(Text::StyleSpan) + 4096;

            if (!cache.Arena.Base) cache.Arena = SArena_MakeSmall();
            if (cache.Count == c_shapeCacheCapacity || cache.Arena.Used + estimatedBytes > c_shapeCacheBudget)
            {
                Perf::Count(Perf::Counter::TextCacheResets);
                ClearShapeCache();
            }

            const size_t cacheMark = cache.Arena.Used;
            Text::ShapedText shaped = {};
            if (!ShapeCoreText(normalized, &cache.Arena, &shaped))
            {
                SArena_Restore(&cache.Arena, cacheMark);
                return false;
            }

            const u32 entryIndex = cache.Count;
            CachedShape& cached = cache.Entries[entryIndex];
            if (!Text::Internal::StoreShapeCacheKey(
                    &cache.Arena, c_shapeCacheBudget, normalized, normalized.FontFamily, hash, &cached.Key))
            {
                const bool cloned = CloneShape(shaped, normalized, arena, outText);
                ReleaseCoreTextOwner((CoreTextShapedOwner*)shaped.BackendOwner);
                SArena_Restore(&cache.Arena, cacheMark);
                return cloned;
            }

            cache.Count++;
            cached.Shaped = shaped;
            S_FAIL_IF(!cache.Index.Insert(hash, entryIndex));
            BindShapeGlyphRecords(&cached.Shaped);
            return CloneShape(cached.Shaped, normalized, arena, outText);
        }

        CTLineRef CreateTruncatedLine(const Text::ShapedText& shaped, f32 width)
        {
            CoreTextShapedOwner* owner = (CoreTextShapedOwner*)shaped.BackendOwner;
            if (!owner || !owner->Line || !owner->BaseFont || width <= 0.0f) return nullptr;

            const SChar ellipsisCharacter = u'\u2026';
            CFStringRef ellipsisString = CFStringCreateWithCharacters(kCFAllocatorDefault, (const UniChar*)&ellipsisCharacter, 1);
            const void* keys[] = { kCTFontAttributeName };
            const void* values[] = { owner->BaseFont };
            CFDictionaryRef attributes =
                CFDictionaryCreate(kCFAllocatorDefault, keys, values, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
            CFAttributedStringRef attributed = CFAttributedStringCreate(kCFAllocatorDefault, ellipsisString, attributes);
            CTLineRef token = CTLineCreateWithAttributedString(attributed);
            CTLineRef result = CTLineCreateTruncatedLine(owner->Line, width, kCTLineTruncationEnd, token);
            CFRelease(token);
            CFRelease(attributed);
            CFRelease(attributes);
            CFRelease(ellipsisString);
            return result;
        }

        FontMetrics FaceMetricsOf(const FontCacheEntry* font)
        {
            FontMetrics metrics = {};
            if (!font) return metrics;
            metrics.Ascent = font->Ascent;
            metrics.Descent = font->Descent;
            metrics.Leading = font->LineHeight - font->Ascent - font->Descent;
            metrics.LineHeight = font->LineHeight;
            metrics.CapHeight = font->CapHeight;
            metrics.CharWidth = font->CharacterWidth;
            metrics.UnderlineOffset = font->UnderlineOffset;
            metrics.UnderlineThickness = font->UnderlineThickness;
            metrics.StrikethroughOffset = font->StrikethroughOffset;
            metrics.StrikethroughThickness = font->StrikethroughThickness;
            return metrics;
        }

        void DrawDecorations(f32 x, f32 baselineY, f32 width, Color color, const FontCacheEntry* font, u16 styleFlags)
        {
            if (!font) return;
            TextPolicy::DrawDecorations(x, baselineY, width, color, FaceMetricsOf(font), styleFlags);
        }

        void DrawShapedText(const SChar* characters, Text::ShapedText& shaped, f32 originX, f32 baselineY, u32 rangeStart = 0,
            u32 rangeLength = UINT32_MAX, const Color* overrideColor = nullptr, const u32* visualClusters = nullptr,
            u32 visualClusterCount = 0)
        {
            BindShapeGlyphRecords(&shaped);
            rangeStart = min(rangeStart, shaped.TextLength);
            const u32 rangeEnd = min(shaped.TextLength, rangeStart + min(rangeLength, shaped.TextLength - rangeStart));
            const bool prepared = visualClusters != nullptr;
            const u32 drawClusterCount = prepared ? visualClusterCount : shaped.ClusterCount;
            DrawListReserveGlyphs(shaped.GlyphCount);
            const ClipEntry clip = DrawListCurrentClip();
            const u32 overridePackedColor = overrideColor ? PackGlyphColor(*overrideColor, g_frameState->CurrentOpacity) : 0;
            u32 packedRunIndex = UINT32_MAX;
            u32 packedRunColor = 0;

            for (u32 drawIndex = 0; drawIndex < drawClusterCount; drawIndex++)
            {
                const u32 clusterIndex = prepared ? visualClusters[drawIndex] : drawIndex;
                if (clusterIndex >= shaped.ClusterCount) continue;
                const Text::ShapedCluster& cluster = shaped.Clusters[clusterIndex];
                const u32 clusterEnd = min(shaped.TextLength, cluster.TextStart + cluster.TextLength);
                if (!prepared && (clusterEnd <= rangeStart || cluster.TextStart >= rangeEnd))
                {
                    continue;
                }

                const u16 runIndex = cluster.RunIndex;
                const bool cpuCull = !LogicalHorizontalRangeInsideClip(clip, originX + cluster.X, originX + cluster.X + cluster.Advance);
                if (cluster.IsColor && cluster.TextLength > 0 && cluster.TextStart + cluster.TextLength <= shaped.TextLength
                    && runIndex < shaped.RunCount)
                {
                    const Text::ShapedRun& run = shaped.Runs[runIndex];
                    if (!overrideColor && packedRunIndex != runIndex)
                    {
                        packedRunIndex = runIndex;
                        packedRunColor = PackGlyphColor(run.TextColor, g_frameState->CurrentOpacity);
                    }
                    const u32 packedColor = overrideColor ? overridePackedColor : packedRunColor;
                    const Color drawColor = overrideColor ? *overrideColor : run.TextColor;
                    if (drawColor.A != 0)
                    {
                        DrawColorCluster(characters + cluster.TextStart, cluster.TextLength, (CTFontRef)run.FontHandle, run.FontId,
                            originX + cluster.X, baselineY, packedColor, cpuCull);
                    }
                    continue;
                }

                const u32 glyphEnd = min(shaped.GlyphCount, cluster.GlyphStart + cluster.GlyphCount);
                for (u32 glyphIndex = cluster.GlyphStart; glyphIndex < glyphEnd; glyphIndex++)
                {
                    Text::ShapedGlyph& glyph = shaped.Glyphs[glyphIndex];
                    if (glyph.RunIndex >= shaped.RunCount) continue;
                    const Text::ShapedRun& run = shaped.Runs[glyph.RunIndex];
                    const Color drawColor = overrideColor ? *overrideColor : run.TextColor;
                    if (drawColor.A == 0) continue;
                    if (!overrideColor && packedRunIndex != glyph.RunIndex)
                    {
                        packedRunIndex = glyph.RunIndex;
                        packedRunColor = PackGlyphColor(run.TextColor, g_frameState->CurrentOpacity);
                    }
                    const u32 packedColor = overrideColor ? overridePackedColor : packedRunColor;
                    const u16 physicalSize64 = PhysicalSize64ForFont((CTFontRef)run.FontHandle);
                    DrawGlyph((CTFontRef)run.FontHandle, run.FontId, glyph.GlyphIndex, physicalSize64, glyph.RecordId, originX + glyph.X,
                        baselineY - glyph.Y, packedColor, cpuCull);
                }
            }
        }

        void DrawShapedDecorations(const Text::ShapedText& shaped, f32 originX, f32 baselineY, u32 rangeStart = 0,
            u32 rangeLength = UINT32_MAX, const Color* overrideColor = nullptr, const u32* visualClusters = nullptr,
            u32 visualClusterCount = 0)
        {
            rangeStart = min(rangeStart, shaped.TextLength);
            const u32 rangeEnd = min(shaped.TextLength, rangeStart + min(rangeLength, shaped.TextLength - rangeStart));
            const bool prepared = visualClusters != nullptr;
            const u32 drawClusterCount = prepared ? visualClusterCount : shaped.ClusterCount;
            for (u32 runIndex = 0; runIndex < shaped.RunCount; ++runIndex)
            {
                const Text::ShapedRun& run = shaped.Runs[runIndex];
                if (!TextPolicy::HasDecoration(run.StyleFlags)) continue;

                f32 left = FLT_MAX;
                f32 right = -FLT_MAX;
                for (u32 drawIndex = 0; drawIndex < drawClusterCount; drawIndex++)
                {
                    const u32 clusterIndex = prepared ? visualClusters[drawIndex] : drawIndex;
                    if (clusterIndex >= shaped.ClusterCount) continue;
                    const Text::ShapedCluster& cluster = shaped.Clusters[clusterIndex];
                    const u32 clusterEnd = min(shaped.TextLength, cluster.TextStart + cluster.TextLength);
                    if (!prepared && (clusterEnd <= rangeStart || cluster.TextStart >= rangeEnd))
                    {
                        continue;
                    }
                    if (cluster.RunIndex != runIndex) continue;
                    left = min(left, cluster.X);
                    right = max(right, cluster.X + cluster.Advance);
                }
                if (left == FLT_MAX || right <= left) continue;
                TextPolicy::DrawDecorations(originX + left, baselineY, right - left, overrideColor ? *overrideColor : run.TextColor,
                    run.Metrics, run.StyleFlags);
            }
        }

        Text::StyleSpan* CreateColorSpans(SArena* arena, const TextColorRange* ranges, u32 rangeCount, u16 styleFlags)
        {
            if (!ranges || rangeCount == 0) return nullptr;
            Text::StyleSpan* spans =
                (Text::StyleSpan*)SArena_Alloc(arena, (size_t)rangeCount * sizeof(Text::StyleSpan), alignof(Text::StyleSpan));
            for (u32 index = 0; index < rangeCount; ++index)
            {
                spans[index] = { ranges[index].StartPosition, ranges[index].Length, ranges[index].TextColor, styleFlags };
            }
            return spans;
        }

        Text::StyleSpan* CreateStyleSpans(SArena* arena, const TextStyleRange* ranges, u32 rangeCount)
        {
            if (!ranges || rangeCount == 0) return nullptr;
            Text::StyleSpan* spans =
                (Text::StyleSpan*)SArena_Alloc(arena, (size_t)rangeCount * sizeof(Text::StyleSpan), alignof(Text::StyleSpan));
            for (u32 index = 0; index < rangeCount; ++index)
            {
                spans[index] = { ranges[index].StartPosition, ranges[index].Length, ranges[index].TextColor, ranges[index].StyleFlags };
            }
            return spans;
        }

        void DrawStyledString(const SChar* characters, u32 length, Rect32 rect, Color defaultColor, const Text::StyleSpan* spans,
            u32 spanCount, const SChar* fontFamily, u16 fontSize, u16 styleFlags)
        {
            const Text::ShapeRequest request = {
                characters,
                length,
                fontFamily,
                fontSize,
                styleFlags,
                defaultColor,
                spans,
                spanCount,
            };
            SArena* frameArena = &g_frameState->FrameArena;
            Text::ShapedText shaped = {};
            if (!Text::Shape(request, frameArena, &shaped)) return;

            const f32 originX = (f32)rect.Left;
            const f32 baselineY = rect.Top + shaped.PrimaryMetrics.Ascent;
            DrawShapedText(characters, shaped, originX, baselineY);
            DrawShapedDecorations(shaped, originX, baselineY);
            Text::Release(&shaped);
        }

        void DrawStringUniform(const SChar* characters, u32 length, Rect32 rect, Color color, const SChar* family, u16 size,
            TextAlign alignment, TextOverflow overflow, u16 styleFlags)
        {
            if (!characters || length == 0 || color.A == 0) return;
            SArena* frameArena = &g_frameState->FrameArena;
            const size_t arenaPosition = frameArena->Used;
            const Text::ShapeRequest request = { characters, length, family, size, styleFlags, {}, nullptr, 0 };
            Text::ShapedText shaped = {};
            if (!Text::Shape(request, frameArena, &shaped))
            {
                SArena_Restore(frameArena, arenaPosition);
                return;
            }

            Text::ShapedText* drawShape = &shaped;
            Text::ShapedText truncatedShape = {};
            CTLineRef truncatedLine = nullptr;
            const f32 availableWidth = (f32)(rect.Right - rect.Left);
            if (overflow == TextOverflow::Ellipsis && shaped.Width > availableWidth)
            {
                truncatedLine = CreateTruncatedLine(shaped, availableWidth);
                CoreTextShapedOwner* owner = (CoreTextShapedOwner*)shaped.BackendOwner;
                if (!truncatedLine || !owner
                    || !PopulateCoreTextShape(request, owner->String, truncatedLine, owner->BaseFont, frameArena, &truncatedShape))
                {
                    if (truncatedLine) CFRelease(truncatedLine);
                    Text::Release(&shaped);
                    SArena_Restore(frameArena, arenaPosition);
                    return;
                }
                drawShape = &truncatedShape;
            }

            u8 horizontal;
            u8 vertical;
            DecomposeTextAlign(alignment, horizontal, vertical);
            f32 originX = (f32)rect.Left;
            if (horizontal == 1) originX = rect.Left + (availableWidth - drawShape->Width) * 0.5f;
            else if (horizontal == 2) originX = rect.Right - drawShape->Width;
            const f32 baselineY = TextPolicy::ResolveBaselineY(rect, drawShape->PrimaryMetrics, vertical);

            const bool clip =
                overflow == TextOverflow::Ellipsis
                || (overflow == TextOverflow::Hidden
                    && (drawShape->Width > availableWidth || drawShape->PrimaryMetrics.LineHeight > (f32)(rect.Bottom - rect.Top)));
            if (clip) PushClipRect(rect);
            DrawShapedText(characters, *drawShape, originX, baselineY, 0, UINT32_MAX, &color);
            DrawShapedDecorations(*drawShape, originX, baselineY, 0, UINT32_MAX, &color);
            if (clip) PopClipRect();

            if (truncatedLine) CFRelease(truncatedLine);
            Text::Release(&shaped);
            SArena_Restore(frameArena, arenaPosition);
        }
    } // namespace

    namespace Text::Backend
    {
        bool Shape(const ShapeRequest& request, SArena* arena, ShapedText* outText)
        {
            @autoreleasepool
            {
                return ShapeCached(request, arena, outText);
            }
        }

        void Release(ShapedText* text)
        {
            if (!text) return;
            if (text->OwnsBackendOwner) ReleaseCoreTextOwner((CoreTextShapedOwner*)text->BackendOwner);
            text->BackendOwner = nullptr;
            text->OwnsBackendOwner = false;
        }

        void ClearCache() { ClearShapeCache(); }
    } // namespace Text::Backend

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
            ClearShapeCache();
            SArena_Release(&g_textState->Shapes.Arena);
            for (u32 index = 0; index < g_textState->FontCount; ++index)
            {
                ReleaseFontEntry(&g_textState->Fonts[index]);
            }
            g_textState->FontCount = 0;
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
        GlyphAtlas::BeginFrame(&g_frameState->FrameArena, g_frameState->DpiScale);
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

            ClearShapeCache();
            for (u32 index = 0; index < g_textState->FontCount; ++index)
            {
                ReleaseFontEntry(&g_textState->Fonts[index]);
            }
            g_textState->FontCount = 0;
            return true;
        }
    }

    void DrawString(SString string, Rect32 rect, Color color, const SChar* fontFamily, u16 fontSize, TextAlign alignment,
        TextOverflow overflow, u16 styleFlags)
    {
        @autoreleasepool
        {
            if (!string.Data || string.Data->Length == 0) return;
            DrawStringUniform(string.Data->Base, string.Data->Length, rect, color, fontFamily, fontSize, alignment, overflow, styleFlags);
        }
    }

    void DrawShapedRange(Text::ShapedText* shaped, const SChar* characters, u32 start, u32 length, Rect32 rect, Color color,
        TextAlign alignment, TextOverflow overflow, const SChar* fontFamily, u16 fontSize, u16 styleFlags, const u32* visualClusters,
        u32 visualClusterCount)
    {
        @autoreleasepool
        {
            if (!g_frameState || !shaped || !characters || length == 0 || color.A == 0) return;

            f32 left = 0.0f;
            f32 right = shaped->Width;
            if (start != 0 || length != shaped->TextLength)
            {
                Text::RangeBounds(*shaped, start, length, &left, &right);
            }
            const f32 width = right - left;
            if (overflow == TextOverflow::Ellipsis && width > (f32)(rect.Right - rect.Left))
            {
                DrawStringUniform(characters + start, length, rect, color, fontFamily, fontSize, alignment, overflow, styleFlags);
                return;
            }
            u8 horizontal = 0;
            u8 vertical = 0;
            DecomposeTextAlign(alignment, horizontal, vertical);

            const f32 availableWidth = (f32)(rect.Right - rect.Left);
            f32 originX = (f32)rect.Left - left;
            if (horizontal == 1)
            {
                originX = (f32)rect.Left + (availableWidth - width) * 0.5f - left;
            }
            else if (horizontal == 2)
            {
                originX = (f32)rect.Right - width - left;
            }

            const f32 baselineY = TextPolicy::ResolveBaselineY(rect, shaped->PrimaryMetrics, vertical);
            const bool clip = overflow != TextOverflow::Visible
                              && (width > availableWidth
                                  || shaped->PrimaryMetrics.LineHeight > (f32)(rect.Bottom - rect.Top));
            if (clip) PushClipRect(rect);
            DrawShapedText(characters, *shaped, originX, baselineY, start, length, &color, visualClusters, visualClusterCount);
            DrawShapedDecorations(*shaped, originX, baselineY, start, length, &color, visualClusters, visualClusterCount);
            if (clip) PopClipRect();
        }
    }

    void DrawString(SString string, Rect32 rect, Color defaultColor, const TextColorRange* colorRanges, u32 rangeCount,
        const SChar* fontFamily, u16 fontSize, u16 styleFlags)
    {
        @autoreleasepool
        {
            if (!string.Data || string.Data->Length == 0) return;
            const u32 length = string.Data->Length;
            SArena* frameArena = &g_frameState->FrameArena;
            const size_t arenaPosition = frameArena->Used;
            Text::StyleSpan* spans = CreateColorSpans(frameArena, colorRanges, rangeCount, styleFlags);
            DrawStyledString(string.Data->Base, length, rect, defaultColor, spans, spans ? rangeCount : 0, fontFamily, fontSize,
                styleFlags);
            SArena_Restore(frameArena, arenaPosition);
        }
    }

    void DrawString(SString string, Rect32 rect, Color defaultColor, const TextStyleRange* styleRanges, u32 rangeCount,
        const SChar* fontFamily, u16 fontSize)
    {
        @autoreleasepool
        {
            if (!string.Data || string.Data->Length == 0) return;
            const u32 length = string.Data->Length;
            SArena* frameArena = &g_frameState->FrameArena;
            const size_t arenaPosition = frameArena->Used;
            Text::StyleSpan* spans = CreateStyleSpans(frameArena, styleRanges, rangeCount);
            DrawStyledString(string.Data->Base, length, rect, defaultColor, spans, spans ? rangeCount : 0, fontFamily, fontSize,
                TextStyle_None);
            SArena_Restore(frameArena, arenaPosition);
        }
    }

    void DrawTextDecorations(Rect32 rect, Color color, const SChar* fontFamily, u16 fontSize, u16 styleFlags)
    {
        if (!TextPolicy::HasDecoration(styleFlags) || color.A == 0 || rect.Right <= rect.Left || rect.Bottom <= rect.Top) return;
        FontCacheEntry* font = GetFont(fontFamily, fontSize, styleFlags);
        PushClipRect(rect);
        DrawDecorations((f32)rect.Left, rect.Top + font->Ascent, (f32)(rect.Right - rect.Left), color, font, styleFlags);
        PopClipRect();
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
    } // namespace

    Size16 MeasureString(const SChar* characters, u32 length, const SChar* fontFamily, u16 fontSize, u16 styleFlags)
    {
        @autoreleasepool
        {
            if (!characters || length == 0) return {};
            SArena* frameArena = &g_frameState->FrameArena;
            const size_t arenaPosition = frameArena->Used;
            const Text::ShapeRequest request = { characters, length, fontFamily, fontSize, styleFlags, {}, nullptr, 0 };
            Text::ShapedText shaped = {};
            if (!Text::Shape(request, frameArena, &shaped))
            {
                SArena_Restore(frameArena, arenaPosition);
                return {};
            }
            const Size16 result = {
                TextPolicy::SaturateDimension(shaped.Width),
                TextPolicy::SaturateDimension(shaped.PrimaryMetrics.LineHeight),
            };
            Text::Release(&shaped);
            SArena_Restore(frameArena, arenaPosition);
            return result;
        }
    }

    Size16 MeasureString(SString string, const SChar* fontFamily, u16 fontSize, u16 styleFlags)
    {
        if (!string.Data || string.Data->Length == 0) return {};
        return MeasureString(string.Data->Base, string.Data->Length, fontFamily, fontSize, styleFlags);
    }

    u32 HitTestString(const SChar* characters, u32 length, f32 relativeX, const SChar* fontFamily, u16 fontSize, u16 styleFlags)
    {
        @autoreleasepool
        {
            if (!characters || length == 0) return 0;
            SArena* frameArena = &g_frameState->FrameArena;
            const size_t arenaPosition = frameArena->Used;
            const Text::ShapeRequest request = { characters, length, fontFamily, fontSize, styleFlags, {}, nullptr, 0 };
            Text::ShapedText shaped = {};
            if (!Text::Shape(request, frameArena, &shaped))
            {
                SArena_Restore(frameArena, arenaPosition);
                return 0;
            }
            const u32 result = Text::HitTest(shaped, relativeX);
            Text::Release(&shaped);
            SArena_Restore(frameArena, arenaPosition);
            return result;
        }
    }

    u32 HitTestString(SString string, f32 relativeX, const SChar* fontFamily, u16 fontSize, u16 styleFlags)
    {
        if (!string.Data) return 0;
        return HitTestString(string.Data->Base, string.Data->Length, relativeX, fontFamily, fontSize, styleFlags);
    }

    void MeasureCaretOffsets(const SChar* characters, u32 length, const u32* positions, u32 positionCount, f32* outWidths,
        const SChar* fontFamily, u16 fontSize, u16 styleFlags)
    {
        @autoreleasepool
        {
            if (!outWidths || positionCount == 0) return;
            if (!characters || length == 0 || !positions)
            {
                for (u32 index = 0; index < positionCount; ++index) outWidths[index] = 0.0f;
                return;
            }

            SArena* frameArena = &g_frameState->FrameArena;
            const size_t arenaPosition = frameArena->Used;
            const Text::ShapeRequest request = { characters, length, fontFamily, fontSize, styleFlags, {}, nullptr, 0 };
            Text::ShapedText shaped = {};
            if (!Text::Shape(request, frameArena, &shaped))
            {
                for (u32 index = 0; index < positionCount; ++index) outWidths[index] = 0.0f;
                SArena_Restore(frameArena, arenaPosition);
                return;
            }
            Text::MeasureCaretOffsets(shaped, positions, positionCount, outWidths);
            Text::Release(&shaped);
            SArena_Restore(frameArena, arenaPosition);
        }
    }

    void MeasureCaretOffsets(SString string, const u32* positions, u32 positionCount, f32* outWidths, const SChar* fontFamily, u16 fontSize,
        u16 styleFlags)
    {
        if (!string.Data)
        {
            if (!outWidths) return;
            for (u32 index = 0; index < positionCount; ++index) outWidths[index] = 0.0f;
            return;
        }
        MeasureCaretOffsets(string.Data->Base, string.Data->Length, positions, positionCount, outWidths, fontFamily, fontSize, styleFlags);
    }

    FontMetrics MeasureFontMetrics(const SChar* fontFamily, u16 fontSize, u16 styleFlags)
    {
        return FaceMetricsOf(GetFont(fontFamily, fontSize, styleFlags));
    }

    void DrawIcon(Icons::Icon icon, Rect32 rect, Color color, u16 fontSize, TextAlign alignment)
    {
        @autoreleasepool
        {
            if (TextPolicy::DrawImageIcon(icon, rect, color, fontSize, alignment)) return;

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
                const f32 width = entry->Width / dpi;
                const f32 height = entry->Height / dpi;
                f32 x = (f32)rect.Left;
                f32 y = (f32)rect.Top;
                if (horizontal == 1) x = rect.Left + ((f32)(rect.Right - rect.Left) - width) * 0.5f;
                else if (horizontal == 2) x = rect.Right - width;
                if (vertical == 1) y = rect.Top + ((f32)(rect.Bottom - rect.Top) - height) * 0.5f;
                else if (vertical == 2) y = rect.Bottom - height;
                RecordSystemSymbol(entry, x, y, color);
                return;
            }

            SArena* frameArena = &g_frameState->FrameArena;
            const size_t arenaPosition = frameArena->Used;
            const Text::ShapeRequest request = {
                characters,
                length,
                symbol.Glyph.Family,
                size,
                TextStyle_None,
                color,
                nullptr,
                0,
            };
            Text::ShapedText shaped = {};
            if (!Text::Shape(request, frameArena, &shaped))
            {
                SArena_Restore(frameArena, arenaPosition);
                return;
            }
            CoreTextShapedOwner* owner = (CoreTextShapedOwner*)shaped.BackendOwner;
            if (!owner || !owner->Line)
            {
                Text::Release(&shaped);
                SArena_Restore(frameArena, arenaPosition);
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
                TextPolicy::ResolveIconBaselineY(rect, FaceMetricsOf(GetFont(symbol.Glyph.Family, size, TextStyle_None)), vertical);
            DrawShapedText(characters, shaped, originX, baselineY);
            Text::Release(&shaped);
            SArena_Restore(frameArena, arenaPosition);
        }
    }

    InlineMetrics MeasureIcon(Icons::Icon icon, u16 fontSize)
    {
        @autoreleasepool
        {
            InlineMetrics imageMetrics = {};
            if (TextPolicy::MeasureImageIcon(icon, fontSize, &imageMetrics)) return imageMetrics;

            if (!icon) return {};
            Icons::Symbol symbol = {};
            SChar characters[2] = {};
            u32 length = 0;
            if (!EncodeIconGlyph(icon, &symbol, characters, &length)) return {};
            const u16 size = TextPolicy::ResolveSize(fontSize);
            const FontMetrics strut = TextPolicy::StrutMetrics(size);

            Size16 natural = {};
            FontMetrics contentFace = strut;
            if (symbol.Kind == Icons::SymbolKind::NamedSystemSymbol)
            {
                GlyphAtlas::Metrics metrics = {};
                if (!GlyphAtlas::GetSymbolMetrics(symbol.SystemName, PhysicalSize64ForLogicalSize(size), &metrics)) return {};
                const f32 dpi = g_frameState->DpiScale;
                natural.Width = TextPolicy::SaturateDimension(metrics.Width / dpi);
                natural.Height = TextPolicy::SaturateDimension(metrics.Height / dpi);
            }
            else
            {
                natural = MeasureString(characters, length, symbol.Glyph.Family, size, TextStyle_None);
                contentFace = FaceMetricsOf(GetFont(symbol.Glyph.Family, size, TextStyle_None));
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

        // CoreGraphics gives us single-channel coverage; there is no ClearType path on this
        // backend, so a monochrome page needs one byte per texel and no more.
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
        bool BeginUploads() { return MetalOwner().RenderEncoder == nil; }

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

                id<MTLBlitCommandEncoder> blit = [commandBuffer blitCommandEncoder];
                if (!blit) return false;
                blit.label = @"LoopUI glyph atlas upload";
                [blit copyFromBuffer:staging
                           sourceOffset:offset
                      sourceBytesPerRow:stagingBytesPerRow
                    sourceBytesPerImage:(size_t)stagingBytesPerRow * height
                             sourceSize:MTLSizeMake(width, height, 1)
                              toTexture:(__bridge id<MTLTexture>)page
                       destinationSlice:0
                       destinationLevel:0
                      destinationOrigin:MTLOriginMake(x, y, 0)];
                [blit endEncoding];
                if (standalone) [commandBuffer commit];
                return true;
            }
        }

        bool RasterizeGlyph(const GlyphRequest& request, SArena* arena, Raster* outRaster)
        {
            CTFontRef logicalFont = (CTFontRef)request.FontHandle;
            if (!logicalFont || !arena || !outRaster) return false;

            const CGFloat physicalSize = (CGFloat)request.PhysicalSize64 / 64.0;
            CTFontRef font = CTFontCreateCopyWithAttributes(logicalFont, physicalSize, nullptr, nullptr);
            if (!font) return false;

            CGGlyph glyph = (CGGlyph)request.GlyphIndex;
            CGRect bounds = CTFontGetBoundingRectsForGlyphs(font, kCTFontOrientationHorizontal, &glyph, nullptr, 1);
            const f32 phaseX = (f32)request.PhaseX / (f32)c_subpixelPhaseCountX;
            const f32 phaseY = (f32)request.PhaseY / (f32)c_subpixelPhaseCountY;
            const i32 left = (i32)floorf((f32)CGRectGetMinX(bounds) + phaseX) - 2;
            const i32 right = (i32)ceilf((f32)CGRectGetMaxX(bounds) + phaseX) + 2;
            const i32 topOffset = (i32)floorf(phaseY - (f32)CGRectGetMaxY(bounds)) - 2;
            const i32 bottomOffset = (i32)ceilf(phaseY - (f32)CGRectGetMinY(bounds)) + 2;
            const u32 width = (u32)max(1, right - left);
            const u32 height = (u32)max(1, bottomOffset - topOffset);
            if (width > UINT16_MAX || height > UINT16_MAX)
            {
                CFRelease(font);
                return false;
            }

            const u32 stride = width;
            u8* pixels = (u8*)SArena_Alloc(arena, (size_t)stride * height, 16);
            memset(pixels, 0, (size_t)stride * height);
            CGContextRef context = CreateTopDownGrayscaleContext(pixels, width, height, stride);
            if (!context)
            {
                CFRelease(font);
                return false;
            }

            const CGPoint position = { (CGFloat)(-left + phaseX), (CGFloat)(bottomOffset - phaseY) };
            CTFontDrawGlyphs(font, &glyph, &position, 1, context);
            CGContextFlush(context);
            CGContextRelease(context);
            CFRelease(font);

            *outRaster = {};
            outRaster->Pixels = pixels;
            outRaster->Width = (u16)width;
            outRaster->Height = (u16)height;
            outRaster->OffsetX = (i16)left;
            outRaster->OffsetY = (i16)topOffset;
            return true;
        }

        bool RasterizeCluster(const ClusterRequest& request, SArena* arena, Raster* outRaster)
        {
            CTFontRef logicalFont = (CTFontRef)request.FontHandle;
            if (!logicalFont || !request.Units || request.UnitCount == 0 || request.UnitCount > Emoji::c_maxEmojiClusterUnits || !arena
                || !outRaster)
                return false;

            const CGFloat physicalSize = (CGFloat)request.PhysicalSize64 / 64.0;
            CTFontRef physicalFont = CTFontCreateCopyWithAttributes(logicalFont, physicalSize, nullptr, nullptr);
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

            const f32 phaseX = (f32)request.PhaseX / (f32)c_subpixelPhaseCountX;
            const f32 phaseY = (f32)request.PhaseY / (f32)c_subpixelPhaseCountY;
            const i32 left = (i32)floorf((f32)CGRectGetMinX(bounds) + phaseX) - 2;
            const i32 right = (i32)ceilf((f32)CGRectGetMaxX(bounds) + phaseX) + 2;
            const i32 topOffset = (i32)floorf(phaseY - (f32)CGRectGetMaxY(bounds)) - 2;
            const i32 bottomOffset = (i32)ceilf(phaseY - (f32)CGRectGetMinY(bounds)) + 2;
            const u32 width = (u32)max(1, right - left);
            const u32 height = (u32)max(1, bottomOffset - topOffset);

            const u32 stride = width * 4;
            u8* pixels = (u8*)SArena_Alloc(arena, (size_t)stride * height, 16);
            memset(pixels, 0, (size_t)stride * height);
            CGContextRef context = CreateTopDownColorContext(pixels, width, height, stride);
            if (context)
            {
                CGContextSetTextPosition(context, (CGFloat)(-left + phaseX), (CGFloat)(bottomOffset - phaseY));
                CTLineDraw(line, context);
                CGContextFlush(context);
                CGContextRelease(context);
            }

            CFRelease(line);
            CFRelease(attributed);
            CFRelease(attributes);
            CFRelease(string);
            CFRelease(physicalFont);
            if (!context) return false;

            *outRaster = {};
            outRaster->Pixels = pixels;
            outRaster->Width = (u16)width;
            outRaster->Height = (u16)height;
            outRaster->OffsetX = (i16)left;
            outRaster->OffsetY = (i16)topOffset;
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
                CGImageRef cgImage = CopySystemSymbolImageOnMainThread(name, physicalSize);
                if (!cgImage)
                {
                    Log::Error("Metal renderer: SF Symbol '%s' is unavailable", name.UTF8String);
                    return false;
                }

                const u32 contentWidth = (u32)CGImageGetWidth(cgImage);
                const u32 contentHeight = (u32)CGImageGetHeight(cgImage);
                if (contentWidth == 0 || contentHeight == 0 || contentWidth > UINT16_MAX - 4 || contentHeight > UINT16_MAX - 4)
                {
                    CGImageRelease(cgImage);
                    return false;
                }

                const u32 width = contentWidth + 4;
                const u32 height = contentHeight + 4;
                u8* pixels = (u8*)SArena_Alloc(arena, (size_t)width * height, 16);
                memset(pixels, 0, (size_t)width * height);
                CGContextRef context = CreateTopDownGrayscaleContext(pixels, width, height, width);
                if (!context)
                {
                    CGImageRelease(cgImage);
                    return false;
                }

                const CGRect destination = CGRectMake(2.0, 2.0, contentWidth, contentHeight);
                CGContextSaveGState(context);
                CGContextClipToMask(context, destination, cgImage);
                CGContextSetGrayFillColor(context, 1.0, 1.0);
                CGContextFillRect(context, destination);
                CGContextRestoreGState(context);
                CGContextFlush(context);
                CGContextRelease(context);
                CGImageRelease(cgImage);

                *outRaster = {};
                outRaster->Pixels = pixels;
                outRaster->Width = (u16)width;
                outRaster->Height = (u16)height;
                return true;
            }
        }
    } // namespace GlyphAtlas::Backend
} // namespace Renderer
