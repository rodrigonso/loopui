#include "loopui/pch_platform.h"
#include "loopui/core/emoji_internal.h"
#include "loopui/platform/renderer/renderer_internal.h"
#include "loopui/platform/renderer/internal/glyph_atlas.h"
#include "loopui/platform/renderer/metal/metal_renderer_internal.h"
#include "loopui/platform/renderer/internal/text.h"
#include "loopui/platform/text/text.h"
#include "loopui/platform/text/text_internal.h"

namespace Renderer
{
    namespace
    {
        static_assert(sizeof(SChar) == sizeof(UniChar));

        constexpr u32 c_maxCachedFonts = 64;
        constexpr u32 c_maxPhysicalFonts = 64;
        constexpr u32 c_initialScratchDimension = 128;

        constexpr u32 c_stagingBufferBytes = 1u << 20;
        constexpr u32 c_blitRowAlignment = 256;

        struct FontCacheEntry
        {
            Typography::FontFamilyKey Family = {};
            u16 Size = 0;
            u16 FontWeight = 0;
            u8 FontStyle = FontStyle_None;
            u8 FontFeatures = FontFeature_None;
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
            SArray<void*> RegisteredFonts = {};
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

        f32 MeasureSingleCharAdvance(CTFontRef font, UniChar ch)
        {
            CGGlyph glyph = 0;
            if (!CTFontGetGlyphsForCharacters(font, &ch, &glyph, 1)) return 0.0f;
            CGSize advance = {};
            CTFontGetAdvancesForGlyphs(font, kCTFontOrientationHorizontal, &glyph, &advance, 1);
            return (f32)advance.width;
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
            metrics.CharWidth = MeasureSingleCharAdvance(font, u'M');
            metrics.SpaceWidth = MeasureSingleCharAdvance(font, u' ');
            return metrics;
        }

        bool IsColorFont(CTFontRef font) { return font && (CTFontGetSymbolicTraits(font) & kCTFontColorGlyphsTrait) != 0; }

        NSString* StringFromSChars(const SChar* characters, u32 length)
        {
            if (!characters) return @"";
            return [[NSString alloc] initWithCharacters:(const unichar*)characters length:length];
        }

        u64 HashCFString(CFStringRef string)
        {
            if (!string) return 0;
            const CFIndex length = CFStringGetLength(string);
            u64 hash = c_hash64Offset;
            UniChar buffer[128];
            for (CFIndex start = 0; start < length;)
            {
                const CFIndex count = std::min<CFIndex>(128, length - start);
                CFStringGetCharacters(string, CFRangeMake(start, count), buffer);
                hash = Hash64Bytes(buffer, (u32)(count * sizeof(UniChar)), hash);
                start += count;
            }
            return hash;
        }

        u64 HashFont(CTFontRef font)
        {
            if (!font) return 0;
            @autoreleasepool
            {
                CFStringRef name = CTFontCopyPostScriptName(font);
                u64 hash = HashCFString(name);
                if (name) CFRelease(name);
                const CTFontSymbolicTraits traits = CTFontGetSymbolicTraits(font);
                hash = Hash64Bytes(&traits, (u32)sizeof(traits), hash);

                CFDictionaryRef traitDict = CTFontCopyTraits(font);
                if (traitDict)
                {
                    CFNumberRef weightNum = (CFNumberRef)CFDictionaryGetValue(traitDict, kCTFontWeightTrait);
                    double weight = 0.0;
                    if (weightNum && CFNumberGetValue(weightNum, kCFNumberDoubleType, &weight))
                    {
                        const i32 weightMilli = (i32)llround(weight * 1000.0);
                        hash = Hash64Value(weightMilli, hash);
                    }
                    CFRelease(traitDict);
                }

                CFDictionaryRef variations = CTFontCopyVariation(font);
                if (variations)
                {
                    NSDictionary* dict = (__bridge NSDictionary*)variations;
                    for (id key in [[dict allKeys] sortedArrayUsingSelector:@selector(compare:)])
                    {
                        const u32 axis = [key respondsToSelector:@selector(unsignedIntValue)] ? [key unsignedIntValue] : 0u;
                        id value = [dict objectForKey:key];
                        const i64 coord = (i64)llround(([value respondsToSelector:@selector(doubleValue)] ? [value doubleValue] : 0.0) * 65536.0);
                        hash = Hash64Value(axis, hash);
                        hash = Hash64Value(coord, hash);
                    }
                    CFRelease(variations);
                }
                return hash;
            }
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

        void ClearFontCaches()
        {
            if (!g_textState) return;
            for (u32 index = 0; index < g_textState->FontCount; ++index)
            {
                ReleaseFontEntry(&g_textState->Fonts[index]);
            }
            g_textState->FontCount = 0;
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
            u8* pixels = (u8*)SArena_AllocRaw(arena, (size_t)rowBytes * height, 16);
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

        CGFloat CoreTextWeightOf(const FontSpec& font)
        {
            const CGFloat stops[9] = {
                NSFontWeightUltraLight, // 100 Thin
                NSFontWeightThin,       // 200 ExtraLight
                NSFontWeightLight,      // 300 Light
                NSFontWeightRegular,    // 400 Regular
                NSFontWeightMedium,     // 500 Medium
                NSFontWeightSemibold,   // 600 SemiBold
                NSFontWeightBold,       // 700 Bold
                NSFontWeightHeavy,      // 800 ExtraBold
                NSFontWeightBlack,      // 900 Black
            };
            const u16 w = font.ResolvedWeight();
            const u32 idx = std::min<u32>((u32)(w - 100u) / 100u, 8u);
            if (idx == 8u) return stops[8];
            const CGFloat t = (CGFloat)((w - 100u) % 100u) / 100.0;
            return stops[idx] + (stops[idx + 1] - stops[idx]) * t;
        }

        CTFontRef ApplyItalicIfNeeded(CTFontRef font, CGFloat size, bool italic)
        {
            if (!font || !italic) return font;
            if ((CTFontGetSymbolicTraits(font) & kCTFontItalicTrait) != 0) return font;
            CTFontRef italicFont = CTFontCreateCopyWithSymbolicTraits(font, size, nullptr, kCTFontItalicTrait, kCTFontItalicTrait);
            if (italicFont)
            {
                CFRelease(font);
                return italicFont;
            }
            return font;
        }

        CTFontRef CreateSystemUIFont(CGFloat size, CGFloat weight, bool italic)
        {
            NSFont* sysFont = [NSFont systemFontOfSize:size weight:weight];
            CTFontRef font = sysFont ? (CTFontRef)CFRetain((__bridge CTFontRef)sysFont)
                                     : CTFontCreateUIFontForLanguage(kCTFontUIFontSystem, size, nullptr);
            return ApplyItalicIfNeeded(font, size, italic);
        }

        CTFontDescriptorRef MatchFontDescriptor(CFStringRef nameAttribute, NSString* name, NSDictionary* traits)
        {
            NSMutableDictionary* attributes = [NSMutableDictionary dictionaryWithCapacity:2];
            attributes[(__bridge NSString*)nameAttribute] = name;
            if (traits) attributes[(__bridge NSString*)kCTFontTraitsAttribute] = traits;
            CTFontDescriptorRef descriptor = CTFontDescriptorCreateWithAttributes((__bridge CFDictionaryRef)attributes);
            if (!descriptor) return nullptr;
            NSSet* mandatory = [NSSet setWithObject:(__bridge NSString*)nameAttribute];
            CTFontDescriptorRef matched = CTFontDescriptorCreateMatchingFontDescriptor(descriptor, (__bridge CFSetRef)mandatory);
            CFRelease(descriptor);
            return matched;
        }

        CTFontRef CreateDescriptorFont(NSString* familyName, CGFloat size, CGFloat weight, bool bold, bool italic)
        {
            NSDictionary* weightTraits = @{ (__bridge NSString*)kCTFontWeightTrait : @(weight) };
            const CTFontSymbolicTraits symbolic = (bold ? kCTFontTraitBold : 0u) | (italic ? kCTFontTraitItalic : 0u);
            NSDictionary* fullTraits = symbolic ? @{
                (__bridge NSString*)kCTFontWeightTrait : @(weight),
                (__bridge NSString*)kCTFontSymbolicTrait : @((uint32_t)symbolic),
            } : weightTraits;

            CTFontDescriptorRef matched = MatchFontDescriptor(kCTFontFamilyNameAttribute, familyName, fullTraits);
            if (!matched && fullTraits != weightTraits)
                matched = MatchFontDescriptor(kCTFontFamilyNameAttribute, familyName, weightTraits);
            if (!matched)
                matched = MatchFontDescriptor(kCTFontNameAttribute, familyName, nullptr);
            if (!matched) return nullptr;

            CTFontRef font = CTFontCreateWithFontDescriptor(matched, size, nullptr);
            CFRelease(matched);
            return ApplyItalicIfNeeded(font, size, italic);
        }

        NSArray* BuildFontFeatureSettings(u8 features)
        {
            features = SanitizeFontFeatures(features);
            if (features == FontFeature_None) return nil;

            NSMutableArray* settings = [NSMutableArray arrayWithCapacity:6];
            auto add = [&](int type, int selector)
            {
                [settings addObject:@{
                    (__bridge NSString*)kCTFontFeatureTypeIdentifierKey : @(type),
                    (__bridge NSString*)kCTFontFeatureSelectorIdentifierKey : @(selector),
                }];
            };
            if (features & FontFeature_TabularNums) add(kNumberSpacingType, kMonospacedNumbersSelector);
            if (features & FontFeature_OldstyleNums) add(kNumberCaseType, kLowerCaseNumbersSelector);
            if (features & FontFeature_SmallCaps) add(kLowerCaseType, kLowerCaseSmallCapsSelector);
            if (features & FontFeature_DisableLigatures)
            {
                add(kLigaturesType, kCommonLigaturesOffSelector);
                add(kContextualAlternatesType, kContextualAlternatesOffSelector);
            }
            else if (features & FontFeature_DiscretionaryLigatures)
            {
                add(kLigaturesType, kRareLigaturesOnSelector);
            }
            if (features & FontFeature_SlashedZero) add(kTypographicExtrasType, kSlashedZeroOnSelector);
            return settings.count > 0 ? settings : nil;
        }

        CTFontRef CreateFont(const FontSpec& resolved)
        {
            @autoreleasepool
            {
                const CGFloat size = (CGFloat)resolved.Size;
                const CGFloat weight = CoreTextWeightOf(resolved);
                // Only request symbolic bold at 700 so 800/900 faces without the bold bit still match by weight trait.
                const bool bold = resolved.ResolvedWeight() == (u16)FontWeight::Bold;
                const bool italic = resolved.IsItalic();
                const u8 features = resolved.ResolvedFeatures();

                const SChar* uiFamily = Typography::FamilyName(Typography::FontRole::UI);
                CTFontRef primary = nullptr;
                NSMutableArray* cascade = nil;

                const SChar* cursor = resolved.Family;
                SChar token[MAX_FONT_FAMILY_NAME] = {};
                while (Typography::NextFontFamilyToken(&cursor, token, MAX_FONT_FAMILY_NAME))
                {
                    const bool isSystemUI = SStr_CompareIgnoreCaseAscii(token, uiFamily) == 0;
                    CTFontRef candidate = isSystemUI
                        ? CreateSystemUIFont(size, weight, italic)
                        : CreateDescriptorFont(StringFromSChars(token, (u32)SStr_Length(token)), size, weight, bold, italic);
                    if (!candidate) continue;

                    if (!primary)
                    {
                        primary = candidate;
                    }
                    else
                    {
                        CTFontDescriptorRef fallbackDesc = CTFontCopyFontDescriptor(candidate);
                        CFRelease(candidate);
                        if (fallbackDesc)
                        {
                            if (!cascade) cascade = [NSMutableArray arrayWithCapacity:4];
                            [cascade addObject:(__bridge id)fallbackDesc];
                            CFRelease(fallbackDesc);
                        }
                    }
                }

                if (!primary)
                {
                    if (resolved.Family && resolved.Family[0] != u'\0')
                    {
                        NSString* requested = StringFromSChars(resolved.Family, (u32)SStr_Length(resolved.Family));
                        Log::Info("Metal renderer: font '%s' was not found; using the system UI font", requested.UTF8String);
                    }
                    primary = CreateSystemUIFont(size, weight, italic);
                }

                NSMutableDictionary* extraAttrs = nil;
                if (primary && cascade && cascade.count > 0)
                {
                    // Preserve CoreText's language-aware default cascade behind the explicit fallback chain.
                    CFArrayRef systemCascade = CTFontCopyDefaultCascadeListForLanguages(primary, nullptr);
                    if (systemCascade)
                    {
                        [cascade addObjectsFromArray:(__bridge NSArray*)systemCascade];
                        CFRelease(systemCascade);
                    }
                    extraAttrs = [NSMutableDictionary dictionaryWithCapacity:2];
                    extraAttrs[(__bridge NSString*)kCTFontCascadeListAttribute] = cascade;
                }
                if (primary)
                {
                    if (NSArray* featureSettings = BuildFontFeatureSettings(features))
                    {
                        if (!extraAttrs) extraAttrs = [NSMutableDictionary dictionaryWithCapacity:1];
                        extraAttrs[(__bridge NSString*)kCTFontFeatureSettingsAttribute] = featureSettings;
                    }
                }
                if (primary && extraAttrs)
                {
                    CTFontDescriptorRef baseDesc = CTFontCopyFontDescriptor(primary);
                    CTFontDescriptorRef updatedDesc = baseDesc
                        ? CTFontDescriptorCreateCopyWithAttributes(baseDesc, (__bridge CFDictionaryRef)extraAttrs)
                        : nullptr;
                    if (baseDesc) CFRelease(baseDesc);
                    if (updatedDesc)
                    {
                        CTFontRef updated = CTFontCreateCopyWithAttributes(primary, 0.0, nullptr, updatedDesc);
                        CFRelease(updatedDesc);
                        if (updated)
                        {
                            CFRelease(primary);
                            primary = updated;
                        }
                    }
                }

                return primary;
            }
        }

        FontCacheEntry* GetFont(FontSpec font)
        {
            const FontSpec resolved = Text::ResolveFont(font);
            const u16 resolvedWeight = resolved.ResolvedWeight();
            const u8 resolvedFeatures = resolved.ResolvedFeatures();

            for (u32 index = 0; index < g_textState->FontCount; ++index)
            {
                FontCacheEntry* entry = &g_textState->Fonts[index];
                if (entry->Size == resolved.Size && entry->FontWeight == resolvedWeight && entry->FontStyle == resolved.Style
                    && entry->FontFeatures == resolvedFeatures && entry->Family.Matches(resolved.Family))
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

            CTFontRef ctFont = CreateFont(resolved);
            if (!ctFont) S_FAIL(S("CoreText could not create a font"));

            FontCacheEntry* entry = &g_textState->Fonts[g_textState->FontCount++];
            *entry = {};
            entry->Family = Typography::FontFamilyKey::Make(resolved.Family);
            entry->Size = resolved.Size;
            entry->FontWeight = resolvedWeight;
            entry->FontStyle = resolved.Style;
            entry->FontFeatures = resolvedFeatures;
            entry->FontHandle = (void*)ctFont;
            entry->FontId = HashFont(ctFont);
            entry->Metrics = MetricsOfFont(ctFont);
            entry->IsColor = IsColorFont(ctFont);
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

        struct SpanFontSlice
        {
            FontSpec Font;
            u32 NextBoundary;
        };

        struct SpanFontCursor
        {
            const Text::ShapeRequest& Request;
            const FontSpec& BaseFont;
            u32 Index = 0;
            u32 ClampedStart = 0;

            SpanFontSlice At(u32 position)
            {
                while (Index < Request.SpanCount)
                {
                    const Text::StyleSpan& span = Request.Spans[Index];
                    if (span.Start >= Request.Length)
                    {
                        Index = Request.SpanCount;
                        break;
                    }
                    const u64 rawEnd = (u64)span.Start + span.Length;
                    const u32 end = rawEnd > Request.Length ? Request.Length : (u32)rawEnd;
                    const u32 start = max(span.Start, ClampedStart);
                    if (start >= end || position >= end)
                    {
                        ClampedStart = max(ClampedStart, end);
                        ++Index;
                        continue;
                    }
                    if (position < start) return { BaseFont, start };
                    return { Text::ResolveSpanFont(BaseFont, span.Font), end };
                }
                return { BaseFont, Request.Length };
            }
        };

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

        CoreTextShapedOwner* CreateCoreTextOwner(const Text::ShapeRequest& request, FontCacheEntry* outBaseFont)
        {
            const FontSpec baseFontSpec = Text::ResolveFont(request.Font);
            FontCacheEntry* baseFont = GetFont(baseFontSpec);
            if (!baseFont || !baseFont->FontHandle) return nullptr;

            CoreTextShapedOwner* owner = new CoreTextShapedOwner();
            owner->BaseFont = (CTFontRef)CFRetain((CTFontRef)baseFont->FontHandle);
            if (outBaseFont)
            {
                *outBaseFont = *baseFont;
                outBaseFont->FontHandle = (void*)owner->BaseFont;
            }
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
            auto ligatureValue = [](u8 features) -> int
            {
                if (features & FontFeature_DisableLigatures) return 0;
                return (features & FontFeature_DiscretionaryLigatures) ? 2 : 1;
            };
            const CFRange lastCluster = request.Length > 0
                ? CFStringGetRangeOfComposedCharactersAtIndex(owner->String, request.Length - 1)
                : CFRangeMake(0, 0);
            const u32 maxSpacingEnd = lastCluster.location != kCFNotFound
                ? (u32)lastCluster.location
                : (request.Length > 0 ? request.Length - 1 : 0);
            auto applyTracking = [&](u32 start, u32 end, f32 spacing, bool removeWhenZero)
            {
                if (maxSpacingEnd == 0 || start >= maxSpacingEnd) return;
                const u32 clampedEnd = min(end, maxSpacingEnd);
                if (clampedEnd <= start) return;
                const CFRange trackingRange = CFRangeMake(start, clampedEnd - start);
                if (spacing != 0.0f)
                {
                    CFAttributedStringSetAttribute(owner->Attributed, trackingRange, kCTTrackingAttributeName, (__bridge CFNumberRef) @(spacing));
                }
                else if (removeWhenZero)
                {
                    CFAttributedStringRemoveAttribute(owner->Attributed, trackingRange, kCTTrackingAttributeName);
                }
            };

            CFAttributedStringReplaceString(owner->Attributed, CFRangeMake(0, 0), owner->String);
            const CFRange fullRange = CFRangeMake(0, request.Length);
            CFAttributedStringSetAttribute(owner->Attributed, fullRange, kCTFontAttributeName, owner->BaseFont);
            CFAttributedStringSetAttribute(owner->Attributed, fullRange, kCTLigatureAttributeName,
                (__bridge CFNumberRef) @(ligatureValue(baseFontSpec.Features)));
            applyTracking(0, request.Length, baseFontSpec.LetterSpacing, false);
            if (baseFontSpec.TabSpaces > 0)
            {
                const CGFloat tabInterval = (CGFloat)Text::ResolveTabStop(baseFontSpec, baseFont->Metrics.SpaceWidth);
                CFArrayRef emptyStops = (__bridge CFArrayRef)@[];
                CTParagraphStyleSetting tabSettings[2] = {
                    { kCTParagraphStyleSpecifierTabStops, sizeof(emptyStops), &emptyStops },
                    { kCTParagraphStyleSpecifierDefaultTabInterval, sizeof(tabInterval), &tabInterval },
                };
                CTParagraphStyleRef paragraphStyle = CTParagraphStyleCreate(tabSettings, 2);
                if (paragraphStyle)
                {
                    CFAttributedStringSetAttribute(owner->Attributed, fullRange, kCTParagraphStyleAttributeName, paragraphStyle);
                    CFRelease(paragraphStyle);
                }
            }

            if (request.Spans && request.SpanCount > 0)
            {
                SpanFontCursor cursor = { request, baseFontSpec };
                for (u32 start = 0; start < request.Length;)
                {
                    const SpanFontSlice slice = cursor.At(start);
                    const FontSpec spanFont = slice.Font;
                    u32 end = slice.NextBoundary;
                    if (end < request.Length) end = NextComposedBoundary(owner->String, request.Length, end - 1);
                    while (end < request.Length)
                    {
                        const SpanFontSlice next = cursor.At(end);
                        if (next.Font != spanFont) break;
                        end = next.NextBoundary;
                        if (end < request.Length) end = NextComposedBoundary(owner->String, request.Length, end - 1);
                    }

                    if (spanFont != baseFontSpec)
                    {
                        const CFRange spanRange = CFRangeMake(start, end - start);
                        FontCacheEntry* font = GetFont(spanFont);
                        if (font && font->FontHandle)
                        {
                            CFAttributedStringSetAttribute(owner->Attributed, spanRange, kCTFontAttributeName, font->FontHandle);
                        }
                        if (spanFont.Features != baseFontSpec.Features)
                        {
                            CFAttributedStringSetAttribute(owner->Attributed, spanRange, kCTLigatureAttributeName,
                                (__bridge CFNumberRef) @(ligatureValue(spanFont.Features)));
                        }
                        if (spanFont.LetterSpacing != baseFontSpec.LetterSpacing)
                        {
                            applyTracking(start, end, spanFont.LetterSpacing, true);
                        }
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
            Text::AllocateShapeStorage(arena, glyphCapacity, glyphCapacity, glyphCapacity, request.Length, true, outText);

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

            const SArenaTemp temporary = SArena_BeginTemp(arena);
            u32 glyphCount = 0;
            u32 clusterCount = 0;
            u32 runCount = 0;
            bool hasRtl = false;
            for (CFIndex nativeRunIndex = 0; nativeRunIndex < nativeRunCount; ++nativeRunIndex)
            {
                CTRunRef nativeRun = (CTRunRef)CFArrayGetValueAtIndex(nativeRuns, nativeRunIndex);
                const CFIndex nativeGlyphCount = CTRunGetGlyphCount(nativeRun);
                if (nativeGlyphCount <= 0) continue;

                const SArenaTemp runScratch = SArena_BeginTemp(arena);
                const CGGlyph* nativeGlyphs = CTRunGetGlyphsPtr(nativeRun);
                if (!nativeGlyphs)
                {
                    CGGlyph* copy = SArena_PushArrayRaw<CGGlyph>(arena, (size_t)nativeGlyphCount);
                    CTRunGetGlyphs(nativeRun, CFRangeMake(0, 0), copy);
                    nativeGlyphs = copy;
                }
                const CGPoint* nativePositions = CTRunGetPositionsPtr(nativeRun);
                if (!nativePositions)
                {
                    CGPoint* copy = SArena_PushArrayRaw<CGPoint>(arena, (size_t)nativeGlyphCount);
                    CTRunGetPositions(nativeRun, CFRangeMake(0, 0), copy);
                    nativePositions = copy;
                }
                const CGSize* nativeAdvances = CTRunGetAdvancesPtr(nativeRun);
                if (!nativeAdvances)
                {
                    CGSize* copy = SArena_PushArrayRaw<CGSize>(arena, (size_t)nativeGlyphCount);
                    CTRunGetAdvances(nativeRun, CFRangeMake(0, 0), copy);
                    nativeAdvances = copy;
                }
                const CFIndex* nativeIndices = CTRunGetStringIndicesPtr(nativeRun);
                if (!nativeIndices)
                {
                    CFIndex* copy = SArena_PushArrayRaw<CFIndex>(arena, (size_t)nativeGlyphCount);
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
                if (runCount >= UINT16_MAX)
                {
                    SArena_EndTemp(temporary);
                    return false;
                }
                const u16 currentOutputRun = (u16)runCount++;
                Text::ShapedRun& outputRun = outText->Runs[currentOutputRun];
                outputRun = {};
                outputRun.FontHandle = font;
                outputRun.FontId = fontId;
                outputRun.Metrics = metrics;
                outputRun.GlyphStart = glyphCount;
                outputRun.FontSize = fontSize;
                outputRun.BidiLevel = bidiLevel;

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

                    const u32 groupGlyphStart = glyphCount;
                    const u32 groupGlyphCount = (u32)(groupEnd - groupStart);
                    if (groupGlyphCount > UINT16_MAX)
                    {
                        SArena_EndTemp(temporary);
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
                            SArena_EndTemp(temporary);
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
                SArena_EndTemp(runScratch);
            }
            SArena_EndTemp(temporary);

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

            Text::FinalizeClusters(outText);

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
            const SArenaTemp start = SArena_BeginTemp(arena);
            FontCacheEntry baseFont = {};
            CoreTextShapedOwner* owner = CreateCoreTextOwner(request, &baseFont);
            if (!owner) return false;
            if (!PopulateCoreTextShape(request, owner->String, owner->Line, &baseFont, arena, outText))
            {
                ReleaseCoreTextOwner(owner);
                SArena_EndTemp(start);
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

        bool ShapeInkBounds(const ShapedText& shaped, f32* outLeft, f32* outTop, f32* outRight, f32* outBottom)
        {
            CoreTextShapedOwner* owner = (CoreTextShapedOwner*)shaped.BackendOwner;
            if (!owner || !owner->Line) return false;
            const CGRect inkBounds = CTLineGetBoundsWithOptions(owner->Line, kCTLineBoundsUseGlyphPathBounds);
            *outLeft = (f32)CGRectGetMinX(inkBounds);
            *outTop = -(f32)CGRectGetMaxY(inkBounds);
            *outRight = (f32)CGRectGetMaxX(inkBounds);
            *outBottom = -(f32)CGRectGetMinY(inkBounds);
            return true;
        }

        bool DrawSystemSymbol(const SChar* systemName, Rect32 rect, Color color, u16 size, u8 horizontalAlign, u8 verticalAlign)
        {
            @autoreleasepool
            {
                const GlyphAtlas::Entry* entry = GlyphAtlas::AcquireSymbol(systemName, PhysicalSize64ForLogicalSize(size));
                if (!entry) return false;
                const f32 dpi = g_frameState->DpiScale;
                const f32 width = SymbolContentExtent(entry->Width) / dpi;
                const f32 height = SymbolContentExtent(entry->Height) / dpi;
                f32 x = (f32)rect.Left;
                f32 y = (f32)rect.Top;
                if (horizontalAlign == 1) x = rect.Left + ((f32)(rect.Right - rect.Left) - width) * 0.5f;
                else if (horizontalAlign == 2) x = rect.Right - width;
                if (verticalAlign == 1) y = rect.Top + ((f32)(rect.Bottom - rect.Top) - height) * 0.5f;
                else if (verticalAlign == 2) y = rect.Bottom - height;
                const f32 padding = (f32)c_symbolPadding / dpi;
                RecordSystemSymbol(entry, x - padding, y - padding, color);
                return true;
            }
        }

        bool MeasureSystemSymbol(const SChar* systemName, u16 size, Size16* outNatural)
        {
            @autoreleasepool
            {
                GlyphAtlas::Metrics metrics = {};
                if (!GlyphAtlas::GetSymbolMetrics(systemName, PhysicalSize64ForLogicalSize(size), &metrics)) return false;
                const f32 dpi = g_frameState->DpiScale;
                outNatural->Width = Text::SaturateDimension(SymbolContentExtent(metrics.Width) / dpi);
                outNatural->Height = Text::SaturateDimension(SymbolContentExtent(metrics.Height) / dpi);
                return true;
            }
        }
    }

    void InitializeTextResources(SArena* permanentArena)
    {
        @autoreleasepool
        {
            g_textState = SArena_Push<TextState>(permanentArena);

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
            ClearFontCaches();
            ReleaseRasterScratch(&g_textState->GrayScratch);
            ReleaseRasterScratch(&g_textState->ColorScratch);
            Typography::Internal::RefreshInstalledFamilies(nullptr);
            for (u32 index = g_textState->RegisteredFonts.Count; index > 0; --index)
            {
                CGFontRef font = (CGFontRef)g_textState->RegisteredFonts.Data[index - 1];
                CFErrorRef error = nullptr;
                CTFontManagerUnregisterGraphicsFont(font, &error);
                if (error) CFRelease(error);
                CGFontRelease(font);
            }
            SArray_ReleaseOwned(&g_textState->RegisteredFonts);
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

            NSData* data = [NSData dataWithBytes:fontData length:fontDataSize];
            const SArenaTemp scratch = SArena_BeginScratch();
            CGFontRef* candidates = nullptr;
            u32 candidateCount = 0;

            CFArrayRef descriptors = CTFontManagerCreateFontDescriptorsFromData((__bridge CFDataRef)data);
            if (descriptors)
            {
                const CFIndex descriptorCount = CFArrayGetCount(descriptors);
                if (descriptorCount > 0)
                {
                    candidates = SArena_PushArrayRaw<CGFontRef>(scratch.Arena, (size_t)descriptorCount);
                    for (CFIndex index = 0; index < descriptorCount; ++index)
                    {
                        CFTypeRef value = CFArrayGetValueAtIndex(descriptors, index);
                        if (!value || CFGetTypeID(value) != CTFontDescriptorGetTypeID()) continue;
                        CTFontRef font = CTFontCreateWithFontDescriptor((CTFontDescriptorRef)value, 0.0, nullptr);
                        if (!font) continue;
                        CGFontRef graphicsFont = CTFontCopyGraphicsFont(font, nullptr);
                        CFRelease(font);
                        if (graphicsFont) candidates[candidateCount++] = graphicsFont;
                    }
                }
                CFRelease(descriptors);
            }

            if (candidateCount == 0)
            {
                CGDataProviderRef provider = CGDataProviderCreateWithCFData((__bridge CFDataRef)data);
                if (provider)
                {
                    CGFontRef single = CGFontCreateWithDataProvider(provider);
                    CGDataProviderRelease(provider);
                    if (single)
                    {
                        candidates = SArena_PushArrayRaw<CGFontRef>(scratch.Arena, 1);
                        candidates[0] = single;
                        candidateCount = 1;
                    }
                }
            }
            if (candidateCount == 0)
            {
                SArena_EndScratch(scratch);
                Log::Error("Metal renderer: in-memory font data contains no usable font faces");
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
                SArena_EndScratch(scratch);
                return false;
            }

            if (!g_textState->RegisteredFonts.OwnedArena)
            {
                g_textState->RegisteredFonts = SArray_MakeOwned<void*>(32, "registered fonts");
            }
            for (u32 index = 0; index < candidateCount; ++index)
            {
                SArray_Push(&g_textState->RegisteredFonts, (void*)candidates[index]);
            }
            SArena_EndScratch(scratch);
            [owner.RegisteredFontData addObject:data];

            ClearFontCaches();
            Typography::Internal::RefreshInstalledFamilies(&g_textState->RegisteredFonts);
            Text::OnFontsChanged();
            return true;
        }
    }

    FontMetrics MeasureFontMetrics(FontSpec font)
    {
        return GetFont(font)->Metrics;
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
                u8* pixels = (u8*)SArena_AllocRaw(arena, (size_t)width * height, 16);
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
