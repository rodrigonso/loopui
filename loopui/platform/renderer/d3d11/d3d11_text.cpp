#include "loopui/pch_platform.h"
#include "loopui/platform/renderer/renderer_internal.h"
#include "loopui/platform/renderer/internal/glyph_atlas.h"
#include "loopui/platform/renderer/internal/text.h"
#include "loopui/platform/renderer/d3d11/d3d11_renderer_internal.h"
#include "loopui/platform/text/text.h"

namespace Renderer
{
    namespace
    {
        struct DWriteFontHandle
        {
            IDWriteFontFace* Face;
            SChar FamilyName[MAX_FONT_FAMILY_NAME];
            DWRITE_FONT_WEIGHT Weight;
            DWRITE_FONT_STYLE Style;
            DWRITE_FONT_STRETCH Stretch;
        };

        FontMetrics FaceMetricsOf(IDWriteFontFace* face, f32 emSize)
        {
            FontMetrics result = {};
            if (!face || emSize <= 0.0f) return result;

            DWRITE_FONT_METRICS metrics = {};
            face->GetMetrics(&metrics);
            if (metrics.designUnitsPerEm == 0) return result;

            const f32 scale = emSize / (f32)metrics.designUnitsPerEm;
            result.Ascent = (f32)metrics.ascent * scale;
            result.Descent = (f32)metrics.descent * scale;
            result.Leading = (f32)metrics.lineGap * scale;
            result.LineHeight = result.Ascent + result.Descent + result.Leading;
            result.CapHeight = (f32)metrics.capHeight * scale;
            result.UnderlineOffset = -(f32)metrics.underlinePosition * scale;
            result.UnderlineThickness = max(1.0f, (f32)metrics.underlineThickness * scale);
            result.StrikethroughOffset = -(f32)metrics.strikethroughPosition * scale;
            result.StrikethroughThickness = max(1.0f, (f32)metrics.strikethroughThickness * scale);

            UINT32 codepoints[2] = { u'M', u' ' };
            UINT16 glyphIndices[2] = {};
            if (SUCCEEDED(face->GetGlyphIndices(codepoints, 2, glyphIndices)))
            {
                DWRITE_GLYPH_METRICS glyphMetrics[2] = {};
                if (SUCCEEDED(face->GetDesignGlyphMetrics(glyphIndices, 2, glyphMetrics, FALSE)))
                {
                    result.CharWidth = (f32)glyphMetrics[0].advanceWidth * scale;
                    result.SpaceWidth = (f32)glyphMetrics[1].advanceWidth * scale;
                }
            }
            return result;
        }

        struct NativeFontHandle
        {
            DWriteFontHandle Backend;
            NativeFontHandle* Next;
            u64 FontId;
        };

        struct ShapedTextOwner
        {
            volatile LONG RefCount;
            NativeFontHandle* Fonts;
        };

        void RetainShapedTextOwner(ShapedTextOwner* owner)
        {
            if (owner) InterlockedIncrement(&owner->RefCount);
        }

        void ReleaseShapedTextOwner(ShapedTextOwner* owner)
        {
            if (!owner || InterlockedDecrement(&owner->RefCount) != 0) return;
            NativeFontHandle* font = owner->Fonts;
            while (font)
            {
                NativeFontHandle* next = font->Next;
                if (font->Backend.Face) font->Backend.Face->Release();
                HeapFree(GetProcessHeap(), 0, font);
                font = next;
            }
            HeapFree(GetProcessHeap(), 0, owner);
        }

        u64 FontIdOf(IDWriteFontFace* face)
        {
            if (!face) return 0;

            u64 hash = Hash64Value((u64)face->GetType());
            hash = Hash64Value((u64)face->GetIndex(), hash);
            hash = Hash64Value((u64)face->GetSimulations(), hash);

            IDWriteFontFace5* face5 = nullptr;
            if (SUCCEEDED(face->QueryInterface(IID_PPV_ARGS(&face5))) && face5)
            {
                const UINT32 axisCount = face5->GetFontAxisValueCount();
                DWRITE_FONT_AXIS_VALUE stackAxes[8] = {};
                DWRITE_FONT_AXIS_VALUE* axes = stackAxes;
                if (axisCount > ARRAYSIZE(stackAxes))
                {
                    axes = (DWRITE_FONT_AXIS_VALUE*)HeapAlloc(GetProcessHeap(), 0, (SIZE_T)axisCount * sizeof(DWRITE_FONT_AXIS_VALUE));
                }
                if (axes && axisCount > 0 && SUCCEEDED(face5->GetFontAxisValues(axes, axisCount)))
                {
                    hash = Hash64Bytes(axes, axisCount * sizeof(DWRITE_FONT_AXIS_VALUE), hash);
                }
                if (axes != stackAxes) HeapFree(GetProcessHeap(), 0, axes);
                face5->Release();
            }

            UINT32 fileCount = 0;
            HRESULT hr = face->GetFiles(&fileCount, nullptr);
            if (SUCCEEDED(hr) && fileCount > 0)
            {
                IDWriteFontFile* stackFiles[4] = {};
                IDWriteFontFile** files = stackFiles;
                if (fileCount > ARRAYSIZE(stackFiles))
                {
                    files = (IDWriteFontFile**)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (SIZE_T)fileCount * sizeof(IDWriteFontFile*));
                }

                if (files)
                {
                    UINT32 returnedCount = fileCount;
                    if (SUCCEEDED(face->GetFiles(&returnedCount, files)))
                    {
                        for (UINT32 i = 0; i < returnedCount; i++)
                        {
                            const void* key = nullptr;
                            UINT32 keySize = 0;
                            IDWriteFontFileLoader* loader = nullptr;
                            if (files[i] && SUCCEEDED(files[i]->GetLoader(&loader)) && loader
                                && SUCCEEDED(files[i]->GetReferenceKey(&key, &keySize)) && key && keySize > 0)
                            {
                                hash = Hash64Bytes(key, keySize, hash);
                            }
                            if (loader) loader->Release();
                            if (files[i]) files[i]->Release();
                        }
                    }
                    if (files != stackFiles) HeapFree(GetProcessHeap(), 0, files);
                }
            }

            if (hash == 0) hash = Hash64Value((u64)(uintptr_t)face);
            return hash ? hash : 1;
        }

        void PopulateFontHandle(IDWriteFontFace* face, DWriteFontHandle* handle)
        {
            if (!handle) return;
            memset(handle, 0, sizeof(*handle));
            handle->Face = face;
            handle->Weight = DWRITE_FONT_WEIGHT_NORMAL;
            handle->Style = DWRITE_FONT_STYLE_NORMAL;
            handle->Stretch = DWRITE_FONT_STRETCH_NORMAL;

            IDWriteFontFace3* face3 = nullptr;
            if (!face || FAILED(face->QueryInterface(IID_PPV_ARGS(&face3))) || !face3) return;
            handle->Weight = face3->GetWeight();
            handle->Style = face3->GetStyle();
            handle->Stretch = face3->GetStretch();

            IDWriteLocalizedStrings* names = nullptr;
            if (SUCCEEDED(face3->GetFamilyNames(&names)) && names)
            {
                UINT32 index = 0;
                BOOL exists = FALSE;
                names->FindLocaleName(ToWide(S("en-us")), &index, &exists);
                if (!exists) index = 0;
                UINT32 length = 0;
                if (SUCCEEDED(names->GetStringLength(index, &length)))
                {
                    length = min(length, (UINT32)MAX_FONT_FAMILY_NAME - 1);
                    if (SUCCEEDED(names->GetString(index, (WCHAR*)handle->FamilyName, length + 1)))
                    {
                        handle->FamilyName[length] = 0;
                    }
                }
                names->Release();
            }
            face3->Release();
        }

        NativeFontHandle* RetainFontHandle(ShapedTextOwner* owner, IDWriteFontFace* face)
        {
            if (!owner || !face) return nullptr;
            for (NativeFontHandle* font = owner->Fonts; font; font = font->Next)
            {
                if (font->Backend.Face == face) return font;
            }

            NativeFontHandle* font = (NativeFontHandle*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(NativeFontHandle));
            if (!font) return nullptr;

            face->AddRef();
            PopulateFontHandle(face, &font->Backend);
            font->FontId = FontIdOf(face);
            font->Next = owner->Fonts;
            owner->Fonts = font;
            return font;
        }

        bool GlyphRangeHasColor(const DWRITE_GLYPH_RUN* glyphRun, u32 glyphStart, u32 glyphCount, DWRITE_MEASURING_MODE measuringMode)
        {
            if (!glyphRun || glyphStart >= glyphRun->glyphCount || glyphCount == 0 || glyphCount > glyphRun->glyphCount - glyphStart)
            {
                return false;
            }

            DWRITE_GLYPH_RUN range = *glyphRun;
            range.glyphCount = glyphCount;
            range.glyphIndices = glyphRun->glyphIndices + glyphStart;
            range.glyphAdvances = glyphRun->glyphAdvances ? glyphRun->glyphAdvances + glyphStart : nullptr;
            range.glyphOffsets = glyphRun->glyphOffsets ? glyphRun->glyphOffsets + glyphStart : nullptr;

            ProcessResources* resources = &g_rendererState->ProcessResources;
            if (resources->DWriteFactory5)
            {
                IDWriteColorGlyphRunEnumerator1* enumerator = nullptr;
                const DWRITE_GLYPH_IMAGE_FORMATS formats =
                    (DWRITE_GLYPH_IMAGE_FORMATS)(DWRITE_GLYPH_IMAGE_FORMATS_COLR | DWRITE_GLYPH_IMAGE_FORMATS_SVG
                                                 | DWRITE_GLYPH_IMAGE_FORMATS_PNG | DWRITE_GLYPH_IMAGE_FORMATS_JPEG
                                                 | DWRITE_GLYPH_IMAGE_FORMATS_TIFF | DWRITE_GLYPH_IMAGE_FORMATS_PREMULTIPLIED_B8G8R8A8);
                HRESULT hr = resources->DWriteFactory5->TranslateColorGlyphRun(D2D1::Point2F(0.0f, 0.0f), &range, nullptr, formats,
                    measuringMode, nullptr, 0, &enumerator);
                if (enumerator) enumerator->Release();
                if (SUCCEEDED(hr)) return true;
            }

            if (!resources->DWriteFactory) return false;
            IDWriteColorGlyphRunEnumerator* enumerator = nullptr;
            HRESULT hr =
                resources->DWriteFactory->TranslateColorGlyphRun(0.0f, 0.0f, &range, nullptr, measuringMode, nullptr, 0, &enumerator);
            if (enumerator) enumerator->Release();
            return SUCCEEDED(hr);
        }

        class TextRendererBase : public IDWriteTextRenderer
        {
          protected:
            ~TextRendererBase() = default;

          public:
            HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** object) noexcept override
            {
                if (!object) return E_POINTER;
                *object = nullptr;
                if (iid == __uuidof(IUnknown) || iid == __uuidof(IDWriteTextRenderer))
                {
                    *object = static_cast<IDWriteTextRenderer*>(this);
                    AddRef();
                    return S_OK;
                }
                if (iid == __uuidof(IDWritePixelSnapping))
                {
                    *object = static_cast<IDWritePixelSnapping*>(this);
                    AddRef();
                    return S_OK;
                }
                return E_NOINTERFACE;
            }

            ULONG STDMETHODCALLTYPE AddRef() noexcept override { return 1; }
            ULONG STDMETHODCALLTYPE Release() noexcept override { return 1; }

            HRESULT STDMETHODCALLTYPE IsPixelSnappingDisabled(void*, BOOL* disabled) noexcept override
            {
                if (!disabled) return E_POINTER;
                *disabled = TRUE;
                return S_OK;
            }

            HRESULT STDMETHODCALLTYPE GetCurrentTransform(void*, DWRITE_MATRIX* transform) noexcept override
            {
                if (!transform) return E_POINTER;
                *transform = { 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f };
                return S_OK;
            }

            HRESULT STDMETHODCALLTYPE GetPixelsPerDip(void*, FLOAT* pixelsPerDip) noexcept override
            {
                if (!pixelsPerDip) return E_POINTER;
                *pixelsPerDip = 1.0f;
                return S_OK;
            }

            HRESULT STDMETHODCALLTYPE DrawUnderline(void*, FLOAT, FLOAT, const DWRITE_UNDERLINE*, IUnknown*) noexcept override
            {
                return S_OK;
            }

            HRESULT STDMETHODCALLTYPE DrawStrikethrough(void*, FLOAT, FLOAT, const DWRITE_STRIKETHROUGH*, IUnknown*) noexcept override
            {
                return S_OK;
            }

            HRESULT STDMETHODCALLTYPE DrawInlineObject(void*, FLOAT, FLOAT, IDWriteInlineObject*, BOOL, BOOL, IUnknown*) noexcept override
            {
                return S_OK;
            }
        };

        u32 CountRunClusters(const DWRITE_GLYPH_RUN* glyphRun, const DWRITE_GLYPH_RUN_DESCRIPTION* description)
        {
            if (!glyphRun || glyphRun->glyphCount == 0) return 0;
            if (!description || !description->clusterMap || description->stringLength == 0)
            {
                return glyphRun->glyphCount;
            }

            u32 count = 0;
            UINT16 previous = UINT16_MAX;
            for (UINT32 i = 0; i < description->stringLength; i++)
            {
                UINT16 current = description->clusterMap[i];
                if (i == 0 || current != previous) count++;
                previous = current;
            }
            return count;
        }

        class CountingTextRenderer final : public TextRendererBase
        {
          public:
            HRESULT STDMETHODCALLTYPE DrawGlyphRun(void*, FLOAT, FLOAT, DWRITE_MEASURING_MODE, const DWRITE_GLYPH_RUN* glyphRun,
                const DWRITE_GLYPH_RUN_DESCRIPTION* description, IUnknown*) noexcept override
            {
                if (!glyphRun) return E_INVALIDARG;
                GlyphCount += glyphRun->glyphCount;
                ClusterCount += CountRunClusters(glyphRun, description);
                RunCount++;
                return S_OK;
            }

            u32 GlyphCount = 0;
            u32 ClusterCount = 0;
            u32 RunCount = 0;
        };

        class CollectingTextRenderer final : public TextRendererBase
        {
          public:
            CollectingTextRenderer(Text::ShapedText* shaped, ShapedTextOwner* owner, u32 glyphCapacity, u32 clusterCapacity,
                u32 runCapacity)
                : Shaped(shaped), Owner(owner), GlyphCapacity(glyphCapacity), ClusterCapacity(clusterCapacity), RunCapacity(runCapacity)
            {
            }

            HRESULT STDMETHODCALLTYPE DrawGlyphRun(void*, FLOAT baselineOriginX, FLOAT, DWRITE_MEASURING_MODE measuringMode,
                const DWRITE_GLYPH_RUN* glyphRun, const DWRITE_GLYPH_RUN_DESCRIPTION* description,
                IUnknown*) noexcept override
            {
                if (!glyphRun || !glyphRun->fontFace) return E_INVALIDARG;
                if (glyphRun->glyphCount > UINT16_MAX) return E_FAIL;
                if (Shaped->RunCount >= RunCapacity || Shaped->GlyphCount + glyphRun->glyphCount > GlyphCapacity)
                {
                    return E_FAIL;
                }

                NativeFontHandle* font = RetainFontHandle(Owner, glyphRun->fontFace);
                if (!font) return E_OUTOFMEMORY;

                const u16 runIndex = (u16)Shaped->RunCount;
                Text::ShapedRun& run = Shaped->Runs[Shaped->RunCount++];
                run = {};
                run.FontHandle = &font->Backend;
                run.FontId = font->FontId;
                run.Metrics = FaceMetricsOf(glyphRun->fontFace, glyphRun->fontEmSize);
                run.GlyphStart = Shaped->GlyphCount;
                run.GlyphCount = glyphRun->glyphCount;
                run.FontSize = glyphRun->fontEmSize;
                run.BidiLevel = (u8)glyphRun->bidiLevel;

                const f32 direction = (glyphRun->bidiLevel & 1) ? -1.0f : 1.0f;
                f32 penX = baselineOriginX;
                for (UINT32 i = 0; i < glyphRun->glyphCount; i++)
                {
                    const DWRITE_GLYPH_OFFSET offset = glyphRun->glyphOffsets ? glyphRun->glyphOffsets[i] : DWRITE_GLYPH_OFFSET{};
                    Text::ShapedGlyph& glyph = Shaped->Glyphs[Shaped->GlyphCount++];
                    glyph.X = penX + direction * offset.advanceOffset;
                    glyph.Y = -offset.ascenderOffset;
                    glyph.RecordId = GlyphAtlas::InvalidGlyphRecord;
                    glyph.GlyphIndex = glyphRun->glyphIndices[i];
                    glyph.RunIndex = runIndex;
                    if (glyphRun->glyphAdvances) penX += direction * glyphRun->glyphAdvances[i];
                }

                if (!description || !description->clusterMap || description->stringLength == 0)
                {
                    for (UINT32 i = 0; i < glyphRun->glyphCount; i++)
                    {
                        if (Shaped->ClusterCount >= ClusterCapacity) return E_FAIL;
                        Text::ShapedCluster& cluster = Shaped->Clusters[Shaped->ClusterCount++];
                        cluster = {};
                        cluster.TextStart = description ? description->textPosition + i : i;
                        cluster.GlyphStart = run.GlyphStart + i;
                        cluster.TextLength = 1;
                        cluster.GlyphCount = 1;
                        cluster.RunIndex = runIndex;
                        cluster.BidiLevel = run.BidiLevel;
                        cluster.IsColor = GlyphRangeHasColor(glyphRun, i, 1, measuringMode);
                    }
                    return S_OK;
                }

                for (UINT32 textOffset = 0; textOffset < description->stringLength;)
                {
                    if (Shaped->ClusterCount >= ClusterCapacity) return E_FAIL;
                    const UINT16 glyphStart = (UINT16)min((u32)description->clusterMap[textOffset], glyphRun->glyphCount);
                    UINT32 textEnd = textOffset + 1;
                    while (textEnd < description->stringLength && description->clusterMap[textEnd] == description->clusterMap[textOffset])
                    {
                        textEnd++;
                    }

                    UINT16 glyphEnd = (UINT16)glyphRun->glyphCount;
                    if ((glyphRun->bidiLevel & 1) == 0)
                    {
                        if (textEnd < description->stringLength)
                        {
                            glyphEnd = description->clusterMap[textEnd];
                        }
                    }
                    else if (textOffset > 0)
                    {
                        glyphEnd = description->clusterMap[textOffset - 1];
                    }
                    glyphEnd = (UINT16)min((u32)glyphEnd, glyphRun->glyphCount);
                    if (glyphEnd < glyphStart) glyphEnd = glyphStart;

                    Text::ShapedCluster& cluster = Shaped->Clusters[Shaped->ClusterCount++];
                    cluster = {};
                    cluster.TextStart = description->textPosition + textOffset;
                    cluster.GlyphStart = run.GlyphStart + glyphStart;
                    cluster.TextLength = (u16)(textEnd - textOffset);
                    cluster.GlyphCount = glyphEnd - glyphStart;
                    cluster.RunIndex = runIndex;
                    cluster.BidiLevel = run.BidiLevel;
                    cluster.IsColor = GlyphRangeHasColor(glyphRun, glyphStart, cluster.GlyphCount, measuringMode);
                    textOffset = textEnd;
                }
                return S_OK;
            }

          private:
            Text::ShapedText* Shaped;
            ShapedTextOwner* Owner;
            u32 GlyphCapacity;
            u32 ClusterCapacity;
            u32 RunCapacity;
        };

        ShadingType ResolveMonochromeGlyphShading(bool translationOnly)
        {
            const Target* target = g_rendererState->CurrentTarget;
            if (!target) return ShadingType::GlyphGrayscale;

            const TextRenderingState& textRendering = target->TextRendering;
            if (!target->NativeWindow || textRendering.PixelGeometry == DWRITE_PIXEL_GEOMETRY_FLAT || textRendering.ClearTypeLevel <= 0.0f)
            {
                return ShadingType::GlyphGrayscale;
            }

            return translationOnly ? ShadingType::GlyphClearType : ShadingType::GlyphGrayscale;
        }

        static_assert(GlyphAtlas::c_pageDimension == LoopUIGlyphAtlasDimension);

        // The atlas key and DirectWrite face must use the same ceiled physical em size.
        u16 PhysicalSize64ForDraw(f32 logicalSize)
        {
            f32 physical = ceilf(logicalSize * g_frameState->DpiScale);
            if (physical < 1.0f) physical = 1.0f;
            if (physical > 1023.0f) physical = 1023.0f;
            return (u16)((u32)physical * 64u);
        }

        u32 CurrentFrameStamp() { return g_frameState ? g_frameState->FrameCounter : 0; }

        DWRITE_FONT_WEIGHT DWriteWeightOf(const FontSpec& font)
        {
            return (DWRITE_FONT_WEIGHT)font.ResolvedWeight();
        }

        DWRITE_FONT_STYLE DWriteStyleOf(const FontSpec& font)
        {
            return font.IsItalic() ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL;
        }

        bool FindSingleFamily(ProcessResources* resources, const SChar* familyName, IDWriteFontCollection** outCollection,
            UINT32* outFamilyIndex)
        {
            if (!resources || !familyName || familyName[0] == u'\0') return false;
            UINT32 familyIndex = 0;
            BOOL exists = FALSE;
            if (resources->AppFontCollection
                && SUCCEEDED(resources->AppFontCollection->FindFamilyName(ToWide(familyName), &familyIndex, &exists)) && exists)
            {
                if (outCollection) *outCollection = resources->AppFontCollection;
                if (outFamilyIndex) *outFamilyIndex = familyIndex;
                return true;
            }
            if (resources->SystemFontCollection
                && SUCCEEDED(resources->SystemFontCollection->FindFamilyName(ToWide(familyName), &familyIndex, &exists)) && exists)
            {
                if (outCollection) *outCollection = resources->SystemFontCollection;
                if (outFamilyIndex) *outFamilyIndex = familyIndex;
                return true;
            }
            return false;
        }

        IDWriteFontCollection* ResolveFontCollection(const SChar* requestedChain, SChar outPrimary[MAX_FONT_FAMILY_NAME],
            UINT32* outFamilyIndex = nullptr, bool logFallback = false)
        {
            ProcessResources* resources = &g_rendererState->ProcessResources;
            const SChar* cursor = requestedChain;
            SChar token[MAX_FONT_FAMILY_NAME] = {};
            while (Typography::NextFontFamilyToken(&cursor, token, MAX_FONT_FAMILY_NAME))
            {
                IDWriteFontCollection* collection = nullptr;
                UINT32 familyIndex = 0;
                if (FindSingleFamily(resources, token, &collection, &familyIndex))
                {
                    SStr_Copy(outPrimary, MAX_FONT_FAMILY_NAME, token);
                    if (outFamilyIndex) *outFamilyIndex = familyIndex;
                    return collection;
                }
            }

            if (logFallback && requestedChain && requestedChain[0] != u'\0')
            {
                Log::Info(S("Font '%s' not found, falling back to system-ui"), requestedChain);
            }
            const SChar* uiFamily = Typography::FamilyName(Typography::FontRole::UI);
            SStr_Copy(outPrimary, MAX_FONT_FAMILY_NAME, uiFamily);
            UINT32 familyIndex = 0;
            BOOL exists = FALSE;
            if (resources->SystemFontCollection)
            {
                resources->SystemFontCollection->FindFamilyName(ToWide(uiFamily), &familyIndex, &exists);
                if (!exists) familyIndex = 0;
            }
            if (outFamilyIndex) *outFamilyIndex = familyIndex;
            return resources->SystemFontCollection;
        }

        u32 AddFallbackChainMappings(ProcessResources* resources, IDWriteFontFallbackBuilder* builder, const SChar* chain)
        {
            if (!resources || !builder || !Typography::HasFamilyFallbackList(chain)) return 0;

            const SChar* cursor = chain;
            SChar token[MAX_FONT_FAMILY_NAME] = {};
            SChar primary[MAX_FONT_FAMILY_NAME] = {};
            bool foundPrimary = false;
            u32 addedMappings = 0;
            constexpr DWRITE_UNICODE_RANGE fullRange = { 0, 0x10FFFF };
            while (Typography::NextFontFamilyToken(&cursor, token, MAX_FONT_FAMILY_NAME))
            {
                IDWriteFontCollection* collection = nullptr;
                if (!FindSingleFamily(resources, token, &collection, nullptr)) continue;
                if (!foundPrimary)
                {
                    SStr_Copy(primary, MAX_FONT_FAMILY_NAME, token);
                    foundPrimary = true;
                    continue;
                }
                const WCHAR* targetFamily = ToWide(token);
                if (SUCCEEDED(builder->AddMapping(&fullRange, 1, &targetFamily, 1, collection, nullptr, ToWide(primary), 1.0f)))
                {
                    addedMappings++;
                }
            }
            return addedMappings;
        }

        template <typename Entry>
        u32 SelectLruSlot(const Entry* entries, u8* count, u32 capacity, bool* evicted = nullptr)
        {
            if (*count < capacity)
            {
                if (evicted) *evicted = false;
                return (*count)++;
            }
            u32 slot = 0;
            u32 oldest = UINT32_MAX;
            for (u32 i = 0; i < capacity; i++)
            {
                if (entries[i].LastUsedFrame > oldest) continue;
                oldest = entries[i].LastUsedFrame;
                slot = i;
            }
            if (evicted) *evicted = true;
            return slot;
        }

        IDWriteFontFallback* BuildFontFallback(ProcessResources* resources, const SChar* const* chains, u32 chainCount)
        {
            IDWriteFontFallbackBuilder* builder = nullptr;
            if (FAILED(resources->DWriteFactory->CreateFontFallbackBuilder(&builder)) || !builder) return nullptr;

            u32 added = 0;
            for (u32 i = 0; i < chainCount; i++) added += AddFallbackChainMappings(resources, builder, chains[i]);

            IDWriteFontFallback* fallback = nullptr;
            if (added > 0)
            {
                IDWriteFontFallback* systemFallback = nullptr;
                if (SUCCEEDED(resources->DWriteFactory->GetSystemFontFallback(&systemFallback)) && systemFallback)
                {
                    builder->AddMappings(systemFallback);
                    systemFallback->Release();
                }
                if (FAILED(builder->CreateFontFallback(&fallback))) fallback = nullptr;
            }
            builder->Release();
            return fallback;
        }

        IDWriteFontFallback* GetCachedFontFallback(const SChar* chain)
        {
            ProcessResources* resources = &g_rendererState->ProcessResources;
            if (!resources || !resources->DWriteFactory || !Typography::HasFamilyFallbackList(chain)) return nullptr;

            const u32 stamp = CurrentFrameStamp();
            for (u32 i = 0; i < resources->FontFallbackCount; i++)
            {
                ProcessResources::CachedFontFallback& cached = resources->FontFallbackCache[i];
                if (cached.Chain.Matches(chain))
                {
                    cached.LastUsedFrame = stamp;
                    return cached.Fallback;
                }
            }

            IDWriteFontFallback* fallback = BuildFontFallback(resources, &chain, 1);

            bool evicted = false;
            const u32 slot = SelectLruSlot(resources->FontFallbackCache, &resources->FontFallbackCount,
                ProcessResources::c_maxCachedFontFallbacks, &evicted);
            if (evicted) S_RELEASE_AND_NULL(resources->FontFallbackCache[slot].Fallback);

            ProcessResources::CachedFontFallback& entry = resources->FontFallbackCache[slot];
            memset(&entry, 0, sizeof(entry));
            entry.Chain = Typography::FontFamilyKey::Make(chain);
            entry.Fallback = fallback;
            entry.LastUsedFrame = stamp;
            return fallback;
        }

        void ApplyLayoutFontFallbacks(ProcessResources* resources, IDWriteTextLayout* layout, const FontSpec& baseFont,
            const Text::ShapeRequest& request)
        {
            const SChar* uniqueChains[16] = {};
            u32 chainCount = 0;
            auto recordChain = [&](const SChar* chain)
            {
                if (!Typography::HasFamilyFallbackList(chain) || chainCount >= 16) return;
                for (u32 i = 0; i < chainCount; i++)
                {
                    if (SStr_Compare(uniqueChains[i], chain) == 0) return;
                }
                uniqueChains[chainCount++] = chain;
            };

            recordChain(baseFont.Family);
            for (u32 i = 0; request.Spans && i < request.SpanCount; i++)
            {
                if (request.Spans[i].Font.Family && Typography::HasFamilyFallbackList(request.Spans[i].Font.Family))
                {
                    recordChain(Text::ResolveFamily(request.Spans[i].Font.Family));
                }
            }
            if (chainCount == 0) return;

            const bool ownedFallback = chainCount > 1;
            IDWriteFontFallback* fallback = ownedFallback
                ? BuildFontFallback(resources, uniqueChains, chainCount)
                : GetCachedFontFallback(uniqueChains[0]);

            if (fallback)
            {
                IDWriteTextLayout2* layout2 = nullptr;
                if (SUCCEEDED(layout->QueryInterface(IID_PPV_ARGS(&layout2))) && layout2)
                {
                    layout2->SetFontFallback(fallback);
                    layout2->Release();
                }
                if (ownedFallback) fallback->Release();
            }
        }

        FontMetrics CreateCachedFontMetrics(const FontSpec& resolved)
        {
            DeviceResources* dr = &g_rendererState->DeviceResources;
            const u32 slot = SelectLruSlot(dr->FontMetricsCache, &dr->FontMetricsCount, DeviceResources::c_maxCachedFontMetrics);

            SChar primaryFamily[MAX_FONT_FAMILY_NAME] = {};
            UINT32 familyIndex = 0;
            IDWriteFontCollection* fontCollection = ResolveFontCollection(resolved.Family, primaryFamily, &familyIndex, true);

            IDWriteFontFamily* fontFamilyObj = nullptr;
            S_FAIL_IF_FAILED(fontCollection->GetFontFamily(familyIndex, &fontFamilyObj));

            IDWriteFont* font = nullptr;
            S_FAIL_IF_FAILED(fontFamilyObj->GetFirstMatchingFont(DWriteWeightOf(resolved), DWRITE_FONT_STRETCH_NORMAL,
                DWriteStyleOf(resolved), &font));
            fontFamilyObj->Release();

            IDWriteFontFace* baseFontFace = nullptr;
            S_FAIL_IF_FAILED(font->CreateFontFace(&baseFontFace));
            font->Release();

            FontMetrics metrics = FaceMetricsOf(baseFontFace, (f32)resolved.Size);
            baseFontFace->Release();

            DeviceResources::CachedFontMetrics& entry = dr->FontMetricsCache[slot];
            memset(&entry, 0, sizeof(entry));
            entry.LastUsedFrame = CurrentFrameStamp();
            entry.FontFamily = Typography::FontFamilyKey::Make(resolved.Family);
            entry.FontSize = resolved.Size;
            entry.FontWeight = resolved.ResolvedWeight();
            entry.FontStyle = resolved.Style;
            entry.Metrics = metrics;
            return metrics;
        }

        FontMetrics GetCachedFontMetrics(FontSpec font)
        {
            const FontSpec resolved = Text::ResolveFont(font);
            const u16 resolvedWeight = resolved.ResolvedWeight();
            DeviceResources* dr = &g_rendererState->DeviceResources;

            for (u32 i = 0; i < dr->FontMetricsCount; i++)
            {
                DeviceResources::CachedFontMetrics& cached = dr->FontMetricsCache[i];
                if (cached.FontSize == resolved.Size && cached.FontWeight == resolvedWeight && cached.FontStyle == resolved.Style
                    && cached.FontFamily.Matches(resolved.Family))
                {
                    cached.LastUsedFrame = CurrentFrameStamp();
                    return cached.Metrics;
                }
            }

            return CreateCachedFontMetrics(resolved);
        }

        bool ApplyLayoutFontStyle(IDWriteTextLayout* layout, DWRITE_TEXT_RANGE range, const FontSpec& font)
        {
            if (range.length == 0) return true;
            return SUCCEEDED(layout->SetFontWeight(DWriteWeightOf(font), range))
                   && SUCCEEDED(layout->SetFontStyle(DWriteStyleOf(font), range));
        }

        bool IsRtlParagraph(const SChar* text, u32 length)
        {
            constexpr u32 chunkCapacity = 256;
            WORD types[chunkCapacity];
            u32 offset = 0;
            while (offset < length)
            {
                u32 count = min(chunkCapacity, length - offset);
                if (offset + count < length && count > 0 && SChar_IsHighSurrogate(text[offset + count - 1]))
                {
                    count--;
                }
                if (count == 0) count = min(2u, length - offset);
                if (!GetStringTypeW(CT_CTYPE2, ToWide(text + offset), (int)count, types))
                {
                    return false;
                }
                for (u32 i = 0; i < count; i++)
                {
                    if (types[i] == C2_RIGHTTOLEFT) return true;
                    if (types[i] == C2_LEFTTORIGHT) return false;
                }
                offset += count;
            }
            return false;
        }

        bool ApplyLayoutTypography(IDWriteFactory3* factory, IDWriteTextLayout* layout, DWRITE_TEXT_RANGE range, u8 features)
        {
            if (range.length == 0) return true;
            features = SanitizeFontFeatures(features);
            if (features == FontFeature_None) return SUCCEEDED(layout->SetTypography(nullptr, range));

            IDWriteTypography* typography = nullptr;
            if (FAILED(factory->CreateTypography(&typography)) || !typography) return false;

            auto add = [&](DWRITE_FONT_FEATURE_TAG tag, UINT32 value) -> bool
            {
                return SUCCEEDED(typography->AddFontFeature({ tag, value }));
            };

            bool ok = true;
            if (features & FontFeature_TabularNums) ok = ok && add(DWRITE_FONT_FEATURE_TAG_TABULAR_FIGURES, 1);
            if (features & FontFeature_OldstyleNums) ok = ok && add(DWRITE_FONT_FEATURE_TAG_OLD_STYLE_FIGURES, 1);
            if (features & FontFeature_SmallCaps) ok = ok && add(DWRITE_FONT_FEATURE_TAG_SMALL_CAPITALS, 1);
            if (features & FontFeature_DisableLigatures)
            {
                ok = ok && add(DWRITE_FONT_FEATURE_TAG_STANDARD_LIGATURES, 0);
                ok = ok && add(DWRITE_FONT_FEATURE_TAG_CONTEXTUAL_LIGATURES, 0);
                ok = ok && add(DWRITE_FONT_FEATURE_TAG_CONTEXTUAL_ALTERNATES, 0);
            }
            else if (features & FontFeature_DiscretionaryLigatures)
            {
                ok = ok && add(DWRITE_FONT_FEATURE_TAG_DISCRETIONARY_LIGATURES, 1);
            }
            if (features & FontFeature_SlashedZero) ok = ok && add(DWRITE_FONT_FEATURE_TAG_SLASHED_ZERO, 1);
            if (ok) ok = SUCCEEDED(layout->SetTypography(typography, range));
            typography->Release();
            return ok;
        }

        u32 TrailingClusterStart(const SChar* text, u32 length)
        {
            if (!text || length == 0) return 0;
            auto prevCodePoint = [&](u32 pos, u32* outCp) -> u32
            {
                if (pos == 0)
                {
                    *outCp = 0;
                    return 0;
                }
                const u16 lo = (u16)text[pos - 1];
                if (lo >= 0xDC00 && lo <= 0xDFFF && pos >= 2)
                {
                    const u16 hi = (u16)text[pos - 2];
                    if (hi >= 0xD800 && hi <= 0xDBFF)
                    {
                        *outCp = 0x10000u + (((u32)(hi - 0xD800) << 10) | (u32)(lo - 0xDC00));
                        return pos - 2;
                    }
                }
                *outCp = lo;
                return pos - 1;
            };
            auto isExtender = [](u32 cp) -> bool
            {
                return (cp >= 0x0300 && cp <= 0x036F) || (cp >= 0x1AB0 && cp <= 0x1AFF)
                    || (cp >= 0x1DC0 && cp <= 0x1DFF) || (cp >= 0x20D0 && cp <= 0x20FF)
                    || (cp >= 0xFE20 && cp <= 0xFE2F) || (cp >= 0xFE00 && cp <= 0xFE0F)
                    || (cp >= 0xE0100 && cp <= 0xE01EF) || (cp >= 0x1F3FB && cp <= 0x1F3FF)
                    || cp == 0x200C || cp == 0x200D;
            };
            u32 cp = 0;
            u32 pos = prevCodePoint(length, &cp);
            while (pos > 0 && isExtender(cp)) pos = prevCodePoint(pos, &cp);
            while (pos > 0)
            {
                u32 beforeCp = 0;
                const u32 beforePos = prevCodePoint(pos, &beforeCp);
                if (beforeCp == 0x200D)
                {
                    pos = beforePos;
                    if (pos > 0) pos = prevCodePoint(pos, &cp);
                    while (pos > 0 && isExtender(cp)) pos = prevCodePoint(pos, &cp);
                    continue;
                }
                if (cp >= 0x1F1E6 && cp <= 0x1F1FF && beforeCp >= 0x1F1E6 && beforeCp <= 0x1F1FF)
                {
                    pos = beforePos;
                }
                break;
            }
            return pos;
        }

        bool ApplyLayoutLetterSpacing(IDWriteTextLayout1* layout1, u32 maxSpacingEnd, DWRITE_TEXT_RANGE range, f32 spacing)
        {
            if (!layout1 || maxSpacingEnd == 0 || range.length == 0 || range.startPosition >= maxSpacingEnd) return true;
            const DWRITE_TEXT_RANGE clamped = { range.startPosition, min(range.length, maxSpacingEnd - range.startPosition) };
            return SUCCEEDED(layout1->SetCharacterSpacing(0.0f, spacing, 0.0f, clamped));
        }

        IDWriteTextLayout* CreateShapingLayout(const Text::ShapeRequest& request)
        {
            ProcessResources* resources = &g_rendererState->ProcessResources;
            if (!resources->DWriteFactory) return nullptr;

            const FontSpec baseFont = Text::ResolveFont(request.Font);
            SChar primaryFamily[MAX_FONT_FAMILY_NAME] = {};
            IDWriteFontCollection* collection = ResolveFontCollection(baseFont.Family, primaryFamily);

            IDWriteTextFormat* format = nullptr;
            HRESULT hr = resources->DWriteFactory->CreateTextFormat(ToWide(primaryFamily), collection, DWriteWeightOf(baseFont),
                DWriteStyleOf(baseFont), DWRITE_FONT_STRETCH_NORMAL, (f32)baseFont.Size, ToWide(S("en-us")), &format);
            if (FAILED(hr) || !format) return nullptr;
            format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            if (baseFont.TabSpaces > 0)
            {
                const FontMetrics fm = GetCachedFontMetrics(baseFont);
                format->SetIncrementalTabStop(Text::ResolveTabStop(baseFont, fm.SpaceWidth));
            }
            const bool rightToLeft = IsRtlParagraph(request.Text, request.Length);
            if (rightToLeft) format->SetReadingDirection(DWRITE_READING_DIRECTION_RIGHT_TO_LEFT);

            IDWriteTextLayout* layout = nullptr;
            hr = resources->DWriteFactory->CreateTextLayout(ToWide(request.Text), request.Length, format, 1048576.0f, 65536.0f, &layout);
            format->Release();
            if (FAILED(hr) || !layout) return nullptr;

            ApplyLayoutFontFallbacks(resources, layout, baseFont, request);

            const DWRITE_TEXT_RANGE fullRange = { 0, request.Length };
            if (baseFont.Features != FontFeature_None
                && !ApplyLayoutTypography(resources->DWriteFactory, layout, fullRange, baseFont.Features))
            {
                layout->Release();
                return nullptr;
            }

            IDWriteTextLayout1* layout1 = nullptr;
            bool needLayout1 = baseFont.LetterSpacing != 0.0f;
            for (u32 i = 0; !needLayout1 && request.Spans && i < request.SpanCount; i++)
            {
                needLayout1 = request.Spans[i].Font.ResolvedLetterSpacing() != 0.0f;
            }
            if (needLayout1 && FAILED(layout->QueryInterface(IID_PPV_ARGS(&layout1)))) layout1 = nullptr;
            const u32 maxSpacingEnd = layout1 ? TrailingClusterStart(request.Text, request.Length) : 0;
            if (layout1 && baseFont.LetterSpacing != 0.0f)
            {
                ApplyLayoutLetterSpacing(layout1, maxSpacingEnd, fullRange, baseFont.LetterSpacing);
            }

            for (u32 i = 0; request.Spans && i < request.SpanCount; i++)
            {
                const Text::StyleSpan& span = request.Spans[i];
                if (span.Start >= request.Length || span.Length == 0) continue;
                const u64 rawEnd = (u64)span.Start + span.Length;
                const u32 end = rawEnd > request.Length ? request.Length : (u32)rawEnd;
                const DWRITE_TEXT_RANGE spanRange = { span.Start, end - span.Start };
                if (span.Font.Family && span.Font.Family[0] != u'\0')
                {
                    const SChar* spanChain = Text::ResolveFamily(span.Font.Family);
                    SChar spanPrimary[MAX_FONT_FAMILY_NAME] = {};
                    IDWriteFontCollection* spanCollection = ResolveFontCollection(spanChain, spanPrimary);
                    if (FAILED(layout->SetFontCollection(spanCollection, spanRange))
                        || FAILED(layout->SetFontFamilyName(ToWide(spanPrimary), spanRange)))
                    {
                        if (layout1) layout1->Release();
                        layout->Release();
                        return nullptr;
                    }
                }
                if (span.Font.Size > 0 && FAILED(layout->SetFontSize((f32)span.Font.Size, spanRange)))
                {
                    if (layout1) layout1->Release();
                    layout->Release();
                    return nullptr;
                }
                const FontSpec resolvedSpan = Text::ResolveSpanFont(baseFont, span.Font);
                if (!ApplyLayoutFontStyle(layout, spanRange, resolvedSpan)
                    || (resolvedSpan.Features != baseFont.Features
                        && !ApplyLayoutTypography(resources->DWriteFactory, layout, spanRange, resolvedSpan.Features)))
                {
                    if (layout1) layout1->Release();
                    layout->Release();
                    return nullptr;
                }
                if (layout1 && resolvedSpan.LetterSpacing != baseFont.LetterSpacing)
                {
                    ApplyLayoutLetterSpacing(layout1, maxSpacingEnd, spanRange, resolvedSpan.LetterSpacing);
                }
            }
            if (layout1) layout1->Release();

            DWRITE_TEXT_METRICS metrics = {};
            if (rightToLeft && SUCCEEDED(layout->GetMetrics(&metrics)))
            {
                const f32 width = max(1.0f, metrics.widthIncludingTrailingWhitespace);
                layout->SetMaxWidth(width);
            }
            return layout;
        }

        void MeasureCaretsByHitTest(IDWriteTextLayout* layout, u32 length, f32* carets)
        {
            for (u32 position = 0; position <= length; position++)
            {
                FLOAT x = 0.0f;
                FLOAT y = 0.0f;
                DWRITE_HIT_TEST_METRICS hit = {};
                HRESULT hr = position < length ? layout->HitTestTextPosition(position, FALSE, &x, &y, &hit)
                                               : layout->HitTestTextPosition(length - 1, TRUE, &x, &y, &hit);
                carets[position] = SUCCEEDED(hr) ? x : (position > 0 ? carets[position - 1] : 0.0f);
            }
        }

        bool MeasureLeftToRightCarets(IDWriteTextLayout* layout, u32 length, SArena* scratch, f32* carets)
        {
            UINT32 count = 0;
            if (layout->GetClusterMetrics(nullptr, 0, &count) != E_NOT_SUFFICIENT_BUFFER || count == 0) return false;
            const SArenaTemp temp = SArena_BeginTemp(scratch);
            auto* clusters = SArena_PushArrayRaw<DWRITE_CLUSTER_METRICS>(scratch, count);
            bool measured = SUCCEEDED(layout->GetClusterMetrics(clusters, count, &count));
            f32 x = 0.0f;
            u32 position = 0;
            for (u32 i = 0; measured && i < count; i++)
            {
                const u32 units = clusters[i].length;
                if (units == 0 || units > length - position)
                {
                    measured = false;
                    break;
                }
                for (u32 unit = 0; unit < units; unit++) carets[position + unit] = x;
                position += units;
                x += clusters[i].width;
            }
            SArena_EndTemp(temp);
            if (!measured || position != length) return false;
            carets[length] = x;
            return true;
        }

        bool ShapeDirectWrite(const Text::ShapeRequest& request, SArena* arena, Text::ShapedText* outText)
        {
            if (!g_rendererState || !arena || !outText) return false;
            // The shaped text stays in the arena; a failure gives back what it took.
            const SArenaTemp start = SArena_BeginTemp(arena);
            Text::ShapedText shaped = {};

            IDWriteTextLayout* layout = CreateShapingLayout(request);
            if (!layout) return false;

            shaped.PrimaryMetrics = GetCachedFontMetrics(request.Font);

            DWRITE_LINE_METRICS lineMetrics = {};
            UINT32 actualLineCount = 0;
            if (SUCCEEDED(layout->GetLineMetrics(&lineMetrics, 1, &actualLineCount)) && actualLineCount > 0)
            {
                shaped.PrimaryMetrics.Ascent = lineMetrics.baseline;
                shaped.PrimaryMetrics.Descent = max(0.0f, lineMetrics.height - lineMetrics.baseline);
                shaped.PrimaryMetrics.Leading = 0.0f;
                shaped.PrimaryMetrics.LineHeight = lineMetrics.height;
            }

            CountingTextRenderer counter;
            if (FAILED(layout->Draw(nullptr, &counter, 0.0f, 0.0f)))
            {
                layout->Release();
                SArena_EndTemp(start);
                return false;
            }
            if (counter.RunCount > UINT16_MAX)
            {
                layout->Release();
                SArena_EndTemp(start);
                return false;
            }

            Text::AllocateShapeStorage(arena, counter.GlyphCount, counter.ClusterCount, counter.RunCount, request.Length, true,
                &shaped);

            ShapedTextOwner* owner = (ShapedTextOwner*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(ShapedTextOwner));
            if (!owner)
            {
                layout->Release();
                SArena_EndTemp(start);
                return false;
            }
            owner->RefCount = 1;

            CollectingTextRenderer collector(&shaped, owner, counter.GlyphCount, counter.ClusterCount, counter.RunCount);
            if (FAILED(layout->Draw(nullptr, &collector, 0.0f, 0.0f)))
            {
                layout->Release();
                ReleaseShapedTextOwner(owner);
                SArena_EndTemp(start);
                return false;
            }

            bool leftToRight = true;
            const Text::ShapedRun* runs = shaped.Runs;
            for (u32 i = 0; i < shaped.RunCount && leftToRight; i++) leftToRight = (runs[i].BidiLevel & 1) == 0;
            if (!leftToRight || !MeasureLeftToRightCarets(layout, request.Length, arena, shaped.CaretOffsets))
            {
                MeasureCaretsByHitTest(layout, request.Length, shaped.CaretOffsets);
            }

            for (u32 i = 0; i < shaped.ClusterCount; i++)
            {
                Text::ShapedCluster& cluster = shaped.Clusters[i];
                const u32 textEnd = min(cluster.TextStart + cluster.TextLength, request.Length);
                const f32 a = shaped.CaretOffsets[min(cluster.TextStart, request.Length)];
                const f32 b = shaped.CaretOffsets[textEnd];
                cluster.X = min(a, b);
                cluster.Advance = fabsf(b - a);
            }

            Text::FinalizeClusters(&shaped);

            DWRITE_TEXT_METRICS metrics = {};
            if (SUCCEEDED(layout->GetMetrics(&metrics)))
            {
                shaped.Width = metrics.widthIncludingTrailingWhitespace;
            }
            shaped.TextLength = request.Length;
            shaped.RasterGeneration = 0;
            shaped.BackendOwner = owner;
            shaped.OwnsBackendOwner = true;
            layout->Release();
            *outText = shaped;
            return true;
        }
    }

    namespace Text::Backend
    {
        bool Shape(const ShapeRequest& request, SArena* arena, ShapedText* outText) { return ShapeDirectWrite(request, arena, outText); }
        void RetainOwner(void* owner) { RetainShapedTextOwner((ShapedTextOwner*)owner); }
        void ReleaseOwner(void* owner) { ReleaseShapedTextOwner((ShapedTextOwner*)owner); }
        u16 PhysicalSize64(const ShapedRun& run) { return PhysicalSize64ForDraw(run.FontSize); }
        u32 MonochromeShading(bool translationOnly) { return (u32)ResolveMonochromeGlyphShading(translationOnly); }

        bool ShapeInkBounds(const ShapedText& shaped, f32* outLeft, f32* outTop, f32* outRight, f32* outBottom)
        {
            bool found = false;
            f32 left = 0.0f;
            f32 top = 0.0f;
            f32 right = 0.0f;
            f32 bottom = 0.0f;
            for (u32 i = 0; i < shaped.GlyphCount; i++)
            {
                const ShapedGlyph& glyph = shaped.Glyphs[i];
                if (glyph.RunIndex >= shaped.RunCount) continue;
                const ShapedRun& run = shaped.Runs[glyph.RunIndex];
                const DWriteFontHandle* font = (const DWriteFontHandle*)run.FontHandle;
                if (!font || !font->Face) continue;

                DWRITE_FONT_METRICS fontMetrics = {};
                font->Face->GetMetrics(&fontMetrics);
                if (fontMetrics.designUnitsPerEm == 0) continue;

                DWRITE_GLYPH_METRICS glyphMetrics = {};
                if (FAILED(font->Face->GetDesignGlyphMetrics(&glyph.GlyphIndex, 1, &glyphMetrics, FALSE))) continue;

                const f32 scale = (f32)run.FontSize / (f32)fontMetrics.designUnitsPerEm;
                const f32 glyphLeft = glyph.X + (f32)glyphMetrics.leftSideBearing * scale;
                const f32 glyphRight = glyph.X + ((f32)glyphMetrics.advanceWidth - (f32)glyphMetrics.rightSideBearing) * scale;
                const f32 glyphTop = glyph.Y - ((f32)glyphMetrics.verticalOriginY - (f32)glyphMetrics.topSideBearing) * scale;
                const f32 glyphBottom =
                    glyph.Y - ((f32)glyphMetrics.verticalOriginY - (f32)glyphMetrics.advanceHeight + (f32)glyphMetrics.bottomSideBearing) * scale;
                left = found ? min(left, glyphLeft) : glyphLeft;
                top = found ? min(top, glyphTop) : glyphTop;
                right = found ? max(right, glyphRight) : glyphRight;
                bottom = found ? max(bottom, glyphBottom) : glyphBottom;
                found = true;
            }
            if (found)
            {
                *outLeft = left;
                *outTop = top;
                *outRight = right;
                *outBottom = bottom;
            }
            return found;
        }

        bool DrawSystemSymbol(const SChar*, Rect32, Color, u16, u8, u8)
        {
            static const bool loggedUnsupportedSymbol = []()
            {
                Log::Error("Renderer: D3D11 backend cannot draw named system symbols");
                return true;
            }();
            (void)loggedUnsupportedSymbol;
            return false;
        }

        bool MeasureSystemSymbol(const SChar*, u16, Size16*) { return false; }
    }

    FontMetrics MeasureFontMetrics(FontSpec font)
    {
        return GetCachedFontMetrics(font);
    }

    void InitializeGlyphAtlas(SArena* permanentArena) { GlyphAtlas::Initialize(permanentArena); }

    void ShutdownGlyphAtlas()
    {
        ReleaseColorGlyphResources();
        GlyphAtlas::Shutdown();
    }

    void OnGlyphAtlasDeviceLoss()
    {
        ReleaseColorGlyphResources();
        GlyphAtlas::OnDeviceLost();
    }

    void OnGlyphAtlasRenderingParamsChange() { GlyphAtlas::OnRasterizationParamsChanged(); }

    namespace
    {
        struct GlyphRaster
        {
            u16 Width = 0;
            u16 Height = 0;
            i16 PhysicalOffsetX = 0;
            i16 PhysicalOffsetY = 0;
            u8* PixelsBGRA = nullptr;
        };

        bool CreateGlyphAnalysis(IDWriteFontFace* face, f32 emSize, u16 glyphIndex, DWRITE_RENDERING_MODE1 renderingMode,
            DWRITE_GRID_FIT_MODE gridFitMode, DWRITE_TEXT_ANTIALIAS_MODE antialiasMode, f32 phaseOffsetX, f32 phaseOffsetY,
            IDWriteGlyphRunAnalysis** out)
        {
            ProcessResources* processResources = &g_rendererState->ProcessResources;
            if (!processResources->DWriteFactory || !face || emSize <= 0.0f) return false;

            f32 advance = 0;
            DWRITE_GLYPH_OFFSET offset = { 0, 0 };
            DWRITE_GLYPH_RUN glyphRun = {};
            glyphRun.fontFace = face;
            glyphRun.fontEmSize = emSize;
            glyphRun.glyphCount = 1;
            glyphRun.glyphIndices = &glyphIndex;
            glyphRun.glyphAdvances = &advance;
            glyphRun.glyphOffsets = &offset;

            HRESULT hr = processResources->DWriteFactory->CreateGlyphRunAnalysis(&glyphRun, nullptr, renderingMode,
                DWRITE_MEASURING_MODE_NATURAL, gridFitMode, antialiasMode, phaseOffsetX, phaseOffsetY, out);
            return SUCCEEDED(hr) && *out;
        }

        bool RasterizeGlyphMasks(IDWriteFontFace* face, f32 emSize, u16 glyphIndex, f32 phaseOffsetX, f32 phaseOffsetY, SArena* arena,
            GlyphRaster* out)
        {
            const Target* target = g_rendererState->CurrentTarget;
            if (!face || !target || !target->TextRendering.RenderingParams) return false;

            DWRITE_RENDERING_MODE1 renderingMode = DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC;
            DWRITE_GRID_FIT_MODE gridFitMode = DWRITE_GRID_FIT_MODE_ENABLED;
            IDWriteFontFace3* face3 = nullptr;
            if (FAILED(face->QueryInterface(IID_PPV_ARGS(&face3))) || !face3) return false;
            HRESULT hr = face3->GetRecommendedRenderingMode(emSize, 96.0f, 96.0f, nullptr, FALSE, DWRITE_OUTLINE_THRESHOLD_ANTIALIASED,
                DWRITE_MEASURING_MODE_NATURAL, target->TextRendering.RenderingParams, &renderingMode, &gridFitMode);
            face3->Release();
            if (FAILED(hr)) return false;

            if (renderingMode == DWRITE_RENDERING_MODE1_DEFAULT || renderingMode == DWRITE_RENDERING_MODE1_OUTLINE)
            {
                renderingMode = DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC;
            }

            if (gridFitMode == DWRITE_GRID_FIT_MODE_DEFAULT)
            {
                gridFitMode = DWRITE_GRID_FIT_MODE_ENABLED;
            }

            IDWriteGlyphRunAnalysis* clearTypeAnalysis = nullptr;
            if (!CreateGlyphAnalysis(face, emSize, glyphIndex, renderingMode, gridFitMode, DWRITE_TEXT_ANTIALIAS_MODE_CLEARTYPE,
                    phaseOffsetX, phaseOffsetY, &clearTypeAnalysis))
            {
                return false;
            }

            IDWriteGlyphRunAnalysis* grayscaleAnalysis = nullptr;
            if (!CreateGlyphAnalysis(face, emSize, glyphIndex, renderingMode, gridFitMode, DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE,
                    phaseOffsetX, phaseOffsetY, &grayscaleAnalysis))
            {
                clearTypeAnalysis->Release();
                return false;
            }

            RECT clearTypeBounds = {};
            RECT grayscaleBounds = {};
            HRESULT clearTypeBoundsHr = clearTypeAnalysis->GetAlphaTextureBounds(DWRITE_TEXTURE_CLEARTYPE_3x1, &clearTypeBounds);
            // A grayscale analysis exposes its antialiased one-byte mask through the 1x1 texture type.
            HRESULT grayscaleBoundsHr = grayscaleAnalysis->GetAlphaTextureBounds(DWRITE_TEXTURE_ALIASED_1x1, &grayscaleBounds);
            if (FAILED(clearTypeBoundsHr) || FAILED(grayscaleBoundsHr))
            {
                grayscaleAnalysis->Release();
                clearTypeAnalysis->Release();
                return false;
            }

            bool clearTypeEmpty = clearTypeBounds.right <= clearTypeBounds.left || clearTypeBounds.bottom <= clearTypeBounds.top;
            bool grayscaleEmpty = grayscaleBounds.right <= grayscaleBounds.left || grayscaleBounds.bottom <= grayscaleBounds.top;
            if (clearTypeEmpty && grayscaleEmpty)
            {
                grayscaleAnalysis->Release();
                clearTypeAnalysis->Release();
                *out = {};
                return true;
            }

            RECT unionBounds = clearTypeEmpty ? grayscaleBounds : clearTypeBounds;
            if (!grayscaleEmpty)
            {
                unionBounds.left = unionBounds.left < grayscaleBounds.left ? unionBounds.left : grayscaleBounds.left;
                unionBounds.top = unionBounds.top < grayscaleBounds.top ? unionBounds.top : grayscaleBounds.top;
                unionBounds.right = unionBounds.right > grayscaleBounds.right ? unionBounds.right : grayscaleBounds.right;
                unionBounds.bottom = unionBounds.bottom > grayscaleBounds.bottom ? unionBounds.bottom : grayscaleBounds.bottom;
            }

            // The atlas can't hold a glyph larger than a page, so one is refused before its pixels
            // are allocated; sizes are computed in size_t, which a 0xFFFF-square glyph would overflow in u32.
            u32 rasterW = (u32)(unionBounds.right - unionBounds.left);
            u32 rasterH = (u32)(unionBounds.bottom - unionBounds.top);
            if (rasterW > GlyphAtlas::c_pageDimension || rasterH > GlyphAtlas::c_pageDimension || unionBounds.left < INT16_MIN
                || unionBounds.left > INT16_MAX || unionBounds.top < INT16_MIN || unionBounds.top > INT16_MAX)
            {
                grayscaleAnalysis->Release();
                clearTypeAnalysis->Release();
                return false;
            }

            const size_t bgraSize = (size_t)rasterW * rasterH * 4;
            u8* bgra = (u8*)SArena_AllocRaw(arena, bgraSize, 16);
            memset(bgra, 0, bgraSize);

            if (!clearTypeEmpty)
            {
                u32 width = (u32)(clearTypeBounds.right - clearTypeBounds.left);
                u32 height = (u32)(clearTypeBounds.bottom - clearTypeBounds.top);
                const size_t size = (size_t)width * height * 3;
                u8* coverage = (u8*)SArena_AllocRaw(arena, size, 16);
                hr = clearTypeAnalysis->CreateAlphaTexture(DWRITE_TEXTURE_CLEARTYPE_3x1, &clearTypeBounds, coverage, (UINT32)size);
                if (FAILED(hr))
                {
                    grayscaleAnalysis->Release();
                    clearTypeAnalysis->Release();
                    return false;
                }

                u32 offsetX = (u32)(clearTypeBounds.left - unionBounds.left);
                u32 offsetY = (u32)(clearTypeBounds.top - unionBounds.top);
                for (u32 y = 0; y < height; y++)
                {
                    for (u32 x = 0; x < width; x++)
                    {
                        u32 src = (y * width + x) * 3;
                        u32 dst = ((y + offsetY) * rasterW + x + offsetX) * 4;
                        bgra[dst + 0] = coverage[src + 2];
                        bgra[dst + 1] = coverage[src + 1];
                        bgra[dst + 2] = coverage[src + 0];
                    }
                }
            }

            if (!grayscaleEmpty)
            {
                u32 width = (u32)(grayscaleBounds.right - grayscaleBounds.left);
                u32 height = (u32)(grayscaleBounds.bottom - grayscaleBounds.top);
                const size_t size = (size_t)width * height;
                u8* coverage = (u8*)SArena_AllocRaw(arena, size, 16);
                hr = grayscaleAnalysis->CreateAlphaTexture(DWRITE_TEXTURE_ALIASED_1x1, &grayscaleBounds, coverage, (UINT32)size);
                if (FAILED(hr))
                {
                    grayscaleAnalysis->Release();
                    clearTypeAnalysis->Release();
                    return false;
                }

                u32 offsetX = (u32)(grayscaleBounds.left - unionBounds.left);
                u32 offsetY = (u32)(grayscaleBounds.top - unionBounds.top);
                for (u32 y = 0; y < height; y++)
                {
                    for (u32 x = 0; x < width; x++)
                    {
                        u32 src = y * width + x;
                        u32 dst = ((y + offsetY) * rasterW + x + offsetX) * 4;
                        bgra[dst + 3] = coverage[src];
                    }
                }
            }

            grayscaleAnalysis->Release();
            clearTypeAnalysis->Release();
            out->Width = (u16)rasterW;
            out->Height = (u16)rasterH;
            out->PhysicalOffsetX = (i16)unionBounds.left;
            out->PhysicalOffsetY = (i16)unionBounds.top;
            out->PixelsBGRA = bgra;
            return true;
        }
    }

    void ReleaseColorGlyphResources()
    {
        if (!g_rendererState) return;
        ColorGlyphResources* cg = &g_rendererState->ColorGlyph;
        S_RELEASE_AND_NULL(cg->ScratchTarget);
        S_RELEASE_AND_NULL(cg->ScratchTexture);
        S_RELEASE_AND_NULL(cg->StagingTexture);
        S_RELEASE_AND_NULL(cg->Brush);
        S_RELEASE_AND_NULL(cg->Context);
        S_RELEASE_AND_NULL(cg->Device);
        S_RELEASE_AND_NULL(cg->Factory);
        cg->ScratchWidth = 0;
        cg->ScratchHeight = 0;
        cg->StagingWidth = 0;
        cg->StagingHeight = 0;
    }

    namespace
    {
        bool EnsureColorGlyphResources()
        {
            ColorGlyphResources* cg = &g_rendererState->ColorGlyph;
            if (cg->Context && cg->Brush) return true;

            ID3D11Device* d3dDevice = g_rendererState->DeviceResources.Device;
            if (!d3dDevice) return false;

            if (!cg->Factory)
            {
                D2D1_FACTORY_OPTIONS opts = {};
                if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), &opts, (void**)&cg->Factory)))
                {
                    return false;
                }
            }

            if (!cg->Device)
            {
                IDXGIDevice* dxgiDevice = nullptr;
                if (FAILED(d3dDevice->QueryInterface(__uuidof(IDXGIDevice), (void**)&dxgiDevice)) || !dxgiDevice) return false;
                HRESULT hr = cg->Factory->CreateDevice(dxgiDevice, &cg->Device);
                dxgiDevice->Release();
                if (FAILED(hr) || !cg->Device) return false;
            }

            if (!cg->Context)
            {
                ID2D1DeviceContext* baseCtx = nullptr;
                if (FAILED(cg->Device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &baseCtx)) || !baseCtx) return false;
                HRESULT hr = baseCtx->QueryInterface(__uuidof(ID2D1DeviceContext4), (void**)&cg->Context);
                baseCtx->Release();
                if (FAILED(hr) || !cg->Context) return false;
                cg->Context->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
            }

            if (!cg->Brush)
            {
                if (FAILED(cg->Context->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White), &cg->Brush)))
                {
                    return false;
                }
            }
            return true;
        }

        bool EnsureColorGlyphScratch(u32 w, u32 h)
        {
            ColorGlyphResources* cg = &g_rendererState->ColorGlyph;
            if (cg->ScratchTarget && cg->ScratchWidth >= w && cg->ScratchHeight >= h) return true;

            u32 newW = cg->ScratchWidth > w ? cg->ScratchWidth : w;
            u32 newH = cg->ScratchHeight > h ? cg->ScratchHeight : h;
            u32 rW = 64;
            while (rW < newW) rW *= 2;
            u32 rH = 64;
            while (rH < newH) rH *= 2;
            if (rW > 2048) rW = 2048;
            if (rH > 2048) rH = 2048;

            S_RELEASE_AND_NULL(cg->ScratchTarget);
            S_RELEASE_AND_NULL(cg->ScratchTexture);

            ID3D11Device* d3dDevice = g_rendererState->DeviceResources.Device;
            D3D11_TEXTURE2D_DESC td = {};
            td.Width = rW;
            td.Height = rH;
            td.MipLevels = 1;
            td.ArraySize = 1;
            td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            td.SampleDesc.Count = 1;
            td.Usage = D3D11_USAGE_DEFAULT;
            td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
            if (FAILED(d3dDevice->CreateTexture2D(&td, nullptr, &cg->ScratchTexture))) return false;

            IDXGISurface* surface = nullptr;
            if (FAILED(cg->ScratchTexture->QueryInterface(__uuidof(IDXGISurface), (void**)&surface)) || !surface) return false;

            D2D1_BITMAP_PROPERTIES1 props = {};
            props.pixelFormat.format = DXGI_FORMAT_B8G8R8A8_UNORM;
            props.pixelFormat.alphaMode = D2D1_ALPHA_MODE_PREMULTIPLIED;
            props.bitmapOptions = D2D1_BITMAP_OPTIONS_TARGET;
            props.dpiX = 96.0f;
            props.dpiY = 96.0f;
            HRESULT hr = cg->Context->CreateBitmapFromDxgiSurface(surface, &props, &cg->ScratchTarget);
            surface->Release();
            if (FAILED(hr) || !cg->ScratchTarget) return false;

            cg->ScratchWidth = rW;
            cg->ScratchHeight = rH;
            return true;
        }

    }

    void ProcessPendingRasterizations() { GlyphAtlas::BeginFrame(g_frameState->FrameArena, g_frameState->DpiScale); }

    namespace GlyphAtlas::Backend
    {
        namespace
        {
            struct AtlasPage
            {
                ID3D11Texture2D* Texture;
                ID3D11ShaderResourceView* SRV;
            };

            constexpr u32 c_maxBackendPages = 16;
            AtlasPage g_pages[c_maxBackendPages];
            u32 g_pageCount = 0;

            ID3D11Texture2D* FindPageTexture(void* handle)
            {
                for (u32 i = 0; i < g_pageCount; i++)
                {
                    if (g_pages[i].SRV == (ID3D11ShaderResourceView*)handle) return g_pages[i].Texture;
                }
                return nullptr;
            }

            bool EnsureClusterStaging(u32 width, u32 height)
            {
                ColorGlyphResources* cg = &g_rendererState->ColorGlyph;
                if (cg->StagingTexture && cg->StagingWidth >= width && cg->StagingHeight >= height) return true;

                u32 newWidth = cg->StagingWidth > width ? cg->StagingWidth : width;
                u32 newHeight = cg->StagingHeight > height ? cg->StagingHeight : height;

                S_RELEASE_AND_NULL(cg->StagingTexture);

                D3D11_TEXTURE2D_DESC desc = {};
                desc.Width = newWidth;
                desc.Height = newHeight;
                desc.MipLevels = 1;
                desc.ArraySize = 1;
                desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
                desc.SampleDesc.Count = 1;
                desc.Usage = D3D11_USAGE_STAGING;
                desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;

                if (FAILED(g_rendererState->DeviceResources.Device->CreateTexture2D(&desc, nullptr, &cg->StagingTexture)))
                {
                    cg->StagingWidth = 0;
                    cg->StagingHeight = 0;
                    return false;
                }

                cg->StagingWidth = newWidth;
                cg->StagingHeight = newHeight;
                return true;
            }
        }

        TexelFormat MonochromePageFormat() { return TexelFormat::BGRA8; }

        void* CreatePage(TexelFormat format, u16 dimension)
        {
            if (g_pageCount >= c_maxBackendPages) return nullptr;

            ID3D11Device* device = g_rendererState->DeviceResources.Device;
            if (!device) return nullptr;

            D3D11_TEXTURE2D_DESC desc = {};
            desc.Width = dimension;
            desc.Height = dimension;
            desc.MipLevels = 1;
            desc.ArraySize = 1;
            desc.Format = format == TexelFormat::BGRA8 ? DXGI_FORMAT_B8G8R8A8_UNORM : DXGI_FORMAT_R8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.Usage = D3D11_USAGE_DEFAULT;
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

            AtlasPage page = {};
            if (FAILED(device->CreateTexture2D(&desc, nullptr, &page.Texture))) return nullptr;
            if (FAILED(device->CreateShaderResourceView(page.Texture, nullptr, &page.SRV)))
            {
                S_RELEASE_AND_NULL(page.Texture);
                return nullptr;
            }

            g_pages[g_pageCount++] = page;
            return page.SRV;
        }

        void DestroyPage(void** page)
        {
            if (!page || !*page) return;

            for (u32 i = 0; i < g_pageCount; i++)
            {
                if (g_pages[i].SRV != (ID3D11ShaderResourceView*)*page) continue;

                S_RELEASE_AND_NULL(g_pages[i].SRV);
                S_RELEASE_AND_NULL(g_pages[i].Texture);
                g_pages[i] = g_pages[--g_pageCount];
                break;
            }
            *page = nullptr;
        }

        bool BeginUploads() { return true; }
        void EndUploads() {}

        bool UploadPage(void* page, u16 x, u16 y, u16 width, u16 height, const u8* pixels, u32 bytesPerRow)
        {
            ID3D11Texture2D* texture = FindPageTexture(page);
            if (!texture || !pixels) return false;

            D3D11_BOX destination = { x, y, 0, (UINT)(x + width), (UINT)(y + height), 1 };
            g_rendererState->DeviceResources.Context->UpdateSubresource(texture, 0, &destination, pixels, bytesPerRow, 0);
            return true;
        }

        bool RasterizeGlyph(const GlyphRequest& request, SArena* arena, Raster* outRaster)
        {
            const DWriteFontHandle* font = (const DWriteFontHandle*)request.FontHandle;
            if (!font || !font->Face || !arena || !outRaster) return false;

            f32 phaseOffsetX = (f32)request.PhaseX / (f32)c_subpixelPhaseCountX;
            f32 phaseOffsetY = (f32)request.PhaseY / (f32)c_subpixelPhaseCountY;
            const f32 physicalSize = (f32)request.PhysicalSize64 / 64.0f;

            GlyphRaster glyphRaster = {};
            if (!RasterizeGlyphMasks(font->Face, physicalSize, request.GlyphIndex, phaseOffsetX, phaseOffsetY, arena, &glyphRaster))
            {
                return false;
            }

            *outRaster = {};
            outRaster->Pixels = glyphRaster.PixelsBGRA;
            outRaster->Width = glyphRaster.Width;
            outRaster->Height = glyphRaster.Height;
            outRaster->OffsetX = glyphRaster.PhysicalOffsetX;
            outRaster->OffsetY = glyphRaster.PhysicalOffsetY;
            return true;
        }

        bool RasterizeCluster(const ClusterRequest& request, SArena* arena, Raster* outRaster)
        {
            if (!request.Units || request.UnitCount == 0 || !arena || !outRaster) return false;
            if (!EnsureColorGlyphResources()) return false;

            ProcessResources* processResources = &g_rendererState->ProcessResources;
            ColorGlyphResources* cg = &g_rendererState->ColorGlyph;
            ID3D11DeviceContext* context = g_rendererState->DeviceResources.Context;

            f32 physicalSize = (f32)request.PhysicalSize64 / 64.0f;
            if (physicalSize < 1.0f) physicalSize = 1.0f;

            const DWriteFontHandle* font = (const DWriteFontHandle*)request.FontHandle;
            const SChar* requestedFamily =
                font && font->FamilyName[0] ? font->FamilyName : Typography::FamilyName(Typography::FontRole::Emoji);
            SChar family[MAX_FONT_FAMILY_NAME] = {};
            IDWriteFontCollection* collection = ResolveFontCollection(requestedFamily, family);
            const DWRITE_FONT_WEIGHT weight = font ? font->Weight : DWRITE_FONT_WEIGHT_NORMAL;
            const DWRITE_FONT_STYLE style = font ? font->Style : DWRITE_FONT_STYLE_NORMAL;
            const DWRITE_FONT_STRETCH stretch = font ? font->Stretch : DWRITE_FONT_STRETCH_NORMAL;

            IDWriteTextFormat* format = nullptr;
            if (FAILED(processResources->DWriteFactory->CreateTextFormat(ToWide(family), collection, weight, style, stretch, physicalSize,
                    ToWide(S("en-us")), &format))
                || !format)
            {
                return false;
            }
            format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);

            f32 maxBox = physicalSize * 8.0f + 8.0f;
            IDWriteTextLayout* layout = nullptr;
            HRESULT hr = processResources->DWriteFactory->CreateTextLayout(ToWide(request.Units), request.UnitCount, format, maxBox, maxBox,
                &layout);
            format->Release();
            if (FAILED(hr) || !layout) return false;

            DWRITE_TEXT_METRICS textMetrics = {};
            layout->GetMetrics(&textMetrics);
            DWRITE_LINE_METRICS lineMetrics = {};
            UINT32 lineCount = 0;
            layout->GetLineMetrics(&lineMetrics, 1, &lineCount);
            f32 baseline = lineCount > 0 ? lineMetrics.baseline : physicalSize;

            DWRITE_OVERHANG_METRICS overhang = {};
            layout->GetOverhangMetrics(&overhang);
            f32 phaseX = (f32)request.PhaseX / (f32)c_subpixelPhaseCountX;
            f32 baselineFloor = floorf(baseline);
            f32 phaseY = (f32)request.PhaseY / (f32)c_subpixelPhaseCountY - (baseline - baselineFloor);

            i32 left = (i32)floorf(-overhang.left + phaseX);
            i32 top = (i32)floorf(-overhang.top + phaseY);
            i32 width = (i32)ceilf(maxBox + overhang.right + phaseX) - left;
            i32 height = (i32)ceilf(maxBox + overhang.bottom + phaseY) - top;
            i32 offsetY = top - (i32)baselineFloor;

            if (width <= 0 || height <= 0 || width > 2048 || height > 2048 || left < INT16_MIN || left > INT16_MAX || offsetY < INT16_MIN
                || offsetY > INT16_MAX)
            {
                layout->Release();
                return false;
            }

            if (!EnsureColorGlyphScratch((u32)width, (u32)height) || !EnsureClusterStaging((u32)width, (u32)height))
            {
                layout->Release();
                return false;
            }

            cg->Context->SetTarget(cg->ScratchTarget);
            cg->Context->BeginDraw();
            cg->Context->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
            D2D1_POINT_2F origin = { phaseX - (f32)left, phaseY - (f32)top };
            cg->Context->DrawTextLayout(origin, layout, cg->Brush, D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
            HRESULT endHr = cg->Context->EndDraw();
            cg->Context->SetTarget(nullptr);
            layout->Release();
            if (FAILED(endHr)) return false;

            D3D11_BOX source = { 0, 0, 0, (UINT)width, (UINT)height, 1 };
            context->CopySubresourceRegion(cg->StagingTexture, 0, 0, 0, 0, cg->ScratchTexture, 0, &source);

            D3D11_MAPPED_SUBRESOURCE mapped = {};
            if (FAILED(context->Map(cg->StagingTexture, 0, D3D11_MAP_READ, 0, &mapped))) return false;

            u32 destinationStride = (u32)width * 4;
            u8* pixels = (u8*)SArena_AllocRaw(arena, destinationStride * (u32)height, 16);
            for (i32 row = 0; row < height; row++)
            {
                memcpy(pixels + (u32)row * destinationStride, (const u8*)mapped.pData + (size_t)row * mapped.RowPitch, destinationStride);
            }
            context->Unmap(cg->StagingTexture, 0);

            *outRaster = {};
            outRaster->Pixels = pixels;
            outRaster->Width = (u16)width;
            outRaster->Height = (u16)height;
            outRaster->OffsetX = (i16)left;
            outRaster->OffsetY = (i16)offsetY;
            outRaster->IsColor = true;
            return true;
        }

        bool RasterizeSymbol(const SymbolRequest&, SArena*, Raster*) { return false; }
    }

}
