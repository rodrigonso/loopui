#include "loopui/pch.h"
#include "loopui/ui/components/text/text_core_internal.h"
#include "loopui/core/emoji.h"
#include "loopui/platform/renderer/glyph_atlas.h"

namespace UI::TextCore
{
    namespace
    {
        constexpr size_t c_wrapArenaFloor = 256u * 1024u;

        SArena* WorkingArena(State* state, SArena* owned, bool reset = false)
        {
            if (state->TransientArena) return state->TransientArena;
            if (!owned->Base) *owned = SArena_MakeSmall();
            if (reset) SArena_Reset(owned);
            return owned;
        }

        struct Candidate
        {
            u32 VisibleEnd;
            f32 VisibleX;
            u32 Next;
            u32 NextUnit;
        };

        const SChar* NormalizeText(const SChar* text, u32* length)
        {
            if (text) return text;
            *length = 0;
            return S("");
        }

        bool IsBreakingSpace(u32 codepoint)
        {
            return codepoint == u' '
                || codepoint == u'\t'
                || codepoint == 0x1680
                || (codepoint >= 0x2000 && codepoint <= 0x2006)
                || codepoint == 0x2008
                || codepoint == 0x2009 
                || codepoint == 0x200A 
                || codepoint == 0x205F 
                || codepoint == 0x3000;
        }

        bool IsBreakAfterChar(u32 codepoint)
        {
            return codepoint == u'-'
                || codepoint == u'/'
                || codepoint == 0x00AD
                || codepoint == 0x2010
                || codepoint == 0x2013 
                || codepoint == 0x2014;
        }

        bool IsCjk(u32 codepoint)
        {
            return (codepoint >= 0x1100 && codepoint <= 0x11FF) || (codepoint >= 0x2E80 && codepoint <= 0x303E)
                || (codepoint >= 0x3041 && codepoint <= 0x33FF) || (codepoint >= 0x3400 && codepoint <= 0x4DBF)
                || (codepoint >= 0x4E00 && codepoint <= 0x9FFF) || (codepoint >= 0xA000 && codepoint <= 0xA4CF)
                || (codepoint >= 0xAC00 && codepoint <= 0xD7A3) || (codepoint >= 0xF900 && codepoint <= 0xFAFF)
                || (codepoint >= 0xFF00 && codepoint <= 0xFF60) || (codepoint >= 0x20000 && codepoint <= 0x2FA1F);
        }

        bool IsNoBreakBefore(u32 codepoint)
        {
            return codepoint == 0x3001 || codepoint == 0x3002
                || codepoint == 0x3009 || codepoint == 0x300B || codepoint == 0x300D
                || codepoint == 0x300F || codepoint == 0x3011 || codepoint == 0x3015
                || codepoint == 0xFF01 || codepoint == 0xFF09 || codepoint == 0xFF0C
                || codepoint == 0xFF0E || codepoint == 0xFF1A || codepoint == 0xFF1B 
                || codepoint == 0xFF1F || codepoint == 0xFF3D || codepoint == 0xFF5D;
        }

        bool IsNoBreakAfter(u32 codepoint)
        {
            return codepoint == 0x3008
                || codepoint == 0x300A
                || codepoint == 0x300C
                || codepoint == 0x300E
                || codepoint == 0x3010
                || codepoint == 0x3014 
                || codepoint == 0xFF08 
                || codepoint == 0xFF3B
                || codepoint == 0xFF5B;
        }

        u32 CodepointAt(const SChar* text, u32 length, u32 index)
        {
            if (index >= length) return 0;
            const u32 first = (u32)(u16)text[index];
            if (first < 0xD800 || first > 0xDFFF) return first;
            u32 codepoint = 0;
            u32 units = 0;
            Emoji::DecodeUtf16(text, length, index, &codepoint, &units);
            return codepoint;
        }

        f32 CaretBoundaryX(const Renderer::Text::ShapedText& shaped, u32 index)
        {
            index = min(index, shaped.TextLength);
            if (shaped.CaretOffsets) return shaped.CaretOffsets[index];

            f32 left = 0.0f;
            f32 right = 0.0f;
            Renderer::Text::RangeBounds(shaped, 0, index, &left, &right);
            return index ? right : left;
        }

        WrapUnitFlags ClassifyWrapUnit(u32 codepoint, u32 nextCodepoint, bool atEnd)
        {
            if (codepoint <= 0x7F)
            {
                if (codepoint == u' ' || codepoint == u'\t')
                {
                    return WrapUnit_BreakingSpace;
                }
                else if (atEnd || codepoint == u'-' || codepoint == u'/')
                {
                    return WrapUnit_BreakAfter;
                }
                return WrapUnit_None;
            }
            if (IsBreakingSpace(codepoint))
            {
                return WrapUnit_BreakingSpace;
            }
            if (atEnd || IsBreakAfterChar(codepoint)
                || ((IsCjk(codepoint) || IsCjk(nextCodepoint)) && !IsNoBreakAfter(codepoint) && !IsNoBreakBefore(nextCodepoint)))
            {
                return WrapUnit_BreakAfter;
            }
            return WrapUnit_None;
        }

        void SetWrapUnitFlag(u8* packedFlags, u32 unitIndex, WrapUnitFlags flags)
        {
            const u32 shift = (unitIndex & 3u) * 2u;
            u8& packed = packedFlags[unitIndex >> 2];
            packed = (u8)((packed & ~(3u << shift)) | ((u32)flags << shift));
        }

        void ClassifyWrapUnits(const SChar* text, u32 length, const WrapUnit* units, u8* packedFlags, u32 unitCount)
        {
            u32 codepoint = unitCount ? CodepointAt(text, length, 0) : 0;
            for (u32 i = 0; i < unitCount; i++)
            {
                const WrapUnit& unit = units[i];
                const bool atEnd = unit.End >= length;
                const u32 nextStart = unit.End;
                const u32 nextCodepoint = !atEnd && i + 1 < unitCount ? CodepointAt(text, length, nextStart) : 0;
                SetWrapUnitFlag(packedFlags, i, ClassifyWrapUnit(codepoint, nextCodepoint, atEnd));
                codepoint = nextCodepoint;
            }
        }

        u32 BuildWrapUnits(SArena* scratch, const SChar* text, u32 length, const Run& run, WrapUnit** outUnits,
            u8** outFlags)
        {
            const auto& shaped = run.Shaped;
            SArray<WrapUnit> units = SArray_Make<WrapUnit>(scratch, max(run.BoundaryCount, 1u));
            for (u32 i = 1; i < run.BoundaryCount; i++)
            {
                const u32 end = run.Boundaries[i].Position;
                SArray_Push(&units, WrapUnit{ end, CaretBoundaryX(shaped, end) });
            }

            const size_t flagBytes = WrapUnitFlagBytes(units.Count);
            u8* packedFlags = flagBytes ? (u8*)SArena_Alloc(scratch, flagBytes, alignof(u8)) : nullptr;
            if (flagBytes) memset(packedFlags, 0, flagBytes);
            ClassifyWrapUnits(text, length, units.Data, packedFlags, units.Count);

            *outUnits = units.Data;
            *outFlags = packedFlags;
            return units.Count;
        }

        u64 HashParagraph(const SChar* text, u32 length)
        {
            u64 hash = 14695981039346656037ull;
            for (u32 i = 0; i < length; i++)
            {
                hash ^= (u64)(u16)text[i];
                hash *= 1099511628211ull;
            }
            hash ^= (u64)length * 1099511628211ull;
            return hash;
        }

        u32 CountParagraphs(const SChar* text, u32 length)
        {
            u32 count = 1;
            for (u32 i = 0; i < length; i++)
            {
                if (text[i] == u'\n') count++;
            }
            return count;
        }

        Renderer::Text::ShapeRequest ShapeRequestFor(const SChar* text, u32 length, const SChar* fontFamily, u16 fontSize, u16 styleFlags)
        {
            return { text, length, fontFamily, fontSize, styleFlags, nullptr, 0 };
        }

        void InitializeParagraphs(const SChar* text, u32 length, Paragraph* paragraphs, ParagraphShape* shapes, u32 count)
        {
            u32 offset = 0;
            for (u32 i = 0; i < count; i++)
            {
                u32 end = offset;
                while (end < length && text[end] != u'\n') end++;

                paragraphs[i].Start = offset;
                paragraphs[i].Length = end - offset;
                paragraphs[i].Hash = HashParagraph(text + offset, end - offset);
                paragraphs[i].Shape = shapes ? &shapes[i] : nullptr;
                offset = end + 1;
            }
        }

        bool AnalyzeParagraph(State* cache, SArena* metricArena, const SChar* text, u32 length, const SChar* fontFamily, u16 fontSize,
            u16 styleFlags, ParagraphShape* outShape)
        {
            *outShape = {};
            const Renderer::Text::ShapeRequest request = ShapeRequestFor(text, length, fontFamily, fontSize, styleFlags);
            State* runs = cache->RunSource ? cache->RunSource : cache;
            outShape->Retained = cache->TransientArena ? Retain(runs, request) : Internal::MakeRun(request);
            if (!outShape->Retained) return false;
            if (cache->TransientArena) Internal::AddRef(outShape->Retained);
            outShape->WrapUnitCount =
                BuildWrapUnits(metricArena, text, length, *outShape->Retained, &outShape->WrapUnits, &outShape->WrapFlags);
            outShape->InitialCaret = CaretBoundaryX(outShape->Retained->Shaped, 0);
            outShape->HasMetrics = true;
            return true;
        }

        bool BreaksWords(const State* cache) { return cache && cache->Configuration.Interaction == Mode::Editable; }

        void PushLine(SArray<Line>* lines, u32 start, u32 visibleEnd, f32 startX, f32 visibleEndX, bool hardBreak)
        {
            Line line = {};
            line.Start = start;
            line.Length = visibleEnd - start;
            line.Left = min(startX, visibleEndX);
            line.Width = fabsf(visibleEndX - startX);
            line.HardBreak = hardBreak;
            SArray_Push(lines, line);
        }

        void LayoutParagraph(SArray<Line>* lines, u32 length, f32 wrapWidth, f32 initialCaret, const WrapUnit* units, const u8* packedFlags,
            u32 unitCount, bool breakWords)
        {
            if (length == 0)
            {
                PushLine(lines, 0, 0, initialCaret, initialCaret, true);
                return;
            }
            const f32 paragraphEndX = units && unitCount ? units[unitCount - 1].BoundaryX : initialCaret;
            if (wrapWidth <= 0.0f || !units || unitCount == 0)
            {
                PushLine(lines, 0, length, initialCaret, paragraphEndX, true);
                return;
            }

            u32 lineStart = 0;
            u32 firstUnit = 0;

            while (lineStart < length)
            {
                Candidate fitting = {};
                bool hasFitting = false;
                bool committed = false;
                u32 overlongEnd = lineStart;
                u32 overlongNextUnit = firstUnit;
                f32 overlongEndX = firstUnit ? units[firstUnit - 1].BoundaryX : initialCaret;
                const f32 lineStartX = overlongEndX;

                for (u32 i = firstUnit; i < unitCount;)
                {
                    const WrapUnit& unit = units[i];
                    const WrapUnitFlags unitFlags = WrapUnitFlagAt(packedFlags, i);
                    const u32 unitStart = i ? units[i - 1].End : 0;
                    const f32 unitStartX = i ? units[i - 1].BoundaryX : initialCaret;

                    Candidate candidate = {};
                    bool hasCandidate = false;
                    if ((unitFlags & WrapUnit_BreakingSpace) != 0)
                    {
                        const u32 visibleEnd = unitStart;
                        const f32 visibleX = unitStartX;
                        u32 next = unit.End;
                        i++;
                        while (i < unitCount && (WrapUnitFlagAt(packedFlags, i) & WrapUnit_BreakingSpace) != 0)
                        {
                            next = units[i].End;
                            i++;
                        }
                        candidate = { visibleEnd, visibleX, next, i };
                        hasCandidate = true;
                    }
                    else
                    {
                        i++;
                        if ((unitFlags & WrapUnit_BreakAfter) != 0)
                        {
                            candidate = { unit.End, unit.BoundaryX, unit.End, i };
                            hasCandidate = true;
                        }
                    }

                    const u32 reached = hasCandidate ? candidate.VisibleEnd : unit.End;
                    const f32 reachedX = hasCandidate ? candidate.VisibleX : unit.BoundaryX;
                    const f32 reachedWidth = fabsf(reachedX - lineStartX);
                    if (reached > lineStart && reachedWidth <= wrapWidth)
                    {
                        overlongEnd = reached;
                        overlongEndX = reachedX;
                        overlongNextUnit = hasCandidate ? candidate.NextUnit : i;
                    }
                    if (hasCandidate && reachedWidth <= wrapWidth)
                    {
                        fitting = candidate;
                        hasFitting = true;
                    }

                    if (hasCandidate && candidate.Next >= length && candidate.VisibleEnd < length)
                    {
                        const f32 fullWidth = fabsf(paragraphEndX - lineStartX);
                        if (fullWidth <= wrapWidth)
                        {
                            fitting = { length, paragraphEndX, length, unitCount };
                            hasFitting = true;
                        }
                        else if (hasFitting)
                        {
                            PushLine(lines, lineStart, fitting.VisibleEnd, lineStartX, fitting.VisibleX, true);
                            lineStart = fitting.Next;
                            firstUnit = fitting.NextUnit;
                            committed = true;
                            break;
                        }
                    }

                    if (reachedWidth > wrapWidth && (hasFitting || hasCandidate))
                    {
                        const Candidate& end = hasFitting ? fitting : candidate;
                        PushLine(lines, lineStart, end.VisibleEnd, lineStartX, end.VisibleX, end.Next >= length);
                        lineStart = end.Next;
                        firstUnit = end.NextUnit;
                        committed = true;
                        break;
                    }
                    if (reachedWidth > wrapWidth && breakWords)
                    {
                        const bool usedFittingEnd = overlongEnd > lineStart;
                        const u32 end = usedFittingEnd ? overlongEnd : unit.End;
                        const f32 endX = usedFittingEnd ? overlongEndX : unit.BoundaryX;
                        PushLine(lines, lineStart, end, lineStartX, endX, end >= length);
                        firstUnit = usedFittingEnd ? overlongNextUnit : i;
                        lineStart = end;
                        committed = true;
                        break;
                    }
                }

                if (committed) continue;
                if (hasFitting)
                {
                    PushLine(lines, lineStart, fitting.VisibleEnd, lineStartX, fitting.VisibleX, true);
                    lineStart = fitting.Next;
                    firstUnit = fitting.NextUnit;
                    continue;
                }

                PushLine(lines, lineStart, length, lineStartX, paragraphEndX, true);
                lineStart = length;
            }
        }

        void WrapParagraph(Paragraph* paragraph, SArena* wrapArena, SArena* scratch, f32 wrapWidth, const ParagraphShape& shape, bool breakWords)
        {
            const size_t scratchMark = scratch->Used;
            Line inlineLines[8] = {};
            SArray<Line> lines = { inlineLines, 0, (u32)(sizeof(inlineLines) / sizeof(inlineLines[0])), scratch, nullptr };
            LayoutParagraph(&lines, paragraph->Length, wrapWidth, shape.InitialCaret, shape.WrapUnits, shape.WrapFlags,
                shape.WrapUnitCount, breakWords);

            paragraph->LineCount = lines.Count;
            paragraph->Lines = (Line*)SArena_Alloc(wrapArena, sizeof(Line) * max(lines.Count, 1u), alignof(Line));
            paragraph->ContentWidth = 0.0f;
            for (u32 i = 0; i < lines.Count; i++)
            {
                paragraph->Lines[i] = lines.Data[i];
                paragraph->ContentWidth = max(paragraph->ContentWidth, lines.Data[i].Width);
            }
            SArena_Restore(scratch, scratchMark);
        }

        size_t LiveWrapBytes(const Paragraph* paragraphs, u32 count)
        {
            size_t total = 0;
            for (u32 i = 0; i < count; i++)
            {
                total += (size_t)paragraphs[i].LineCount * sizeof(Line);
            }
            return total;
        }

        template <typename T> T* CloneArray(SArena* arena, const T* source, size_t count)
        {
            if (count == 0) return nullptr;
            T* copy = (T*)SArena_Alloc(arena, count * sizeof(T), alignof(T));
            if (source) memcpy(copy, source, count * sizeof(T));
            else memset(copy, 0, count * sizeof(T));
            return copy;
        }

        size_t ProjectAllocation(size_t used, size_t bytes, size_t alignment)
        {
            if (bytes == 0) return used;
            const size_t aligned = (used + alignment - 1) & ~(alignment - 1);
            if (aligned < used || bytes > SIZE_MAX - aligned) return SIZE_MAX;
            return aligned + bytes;
        }

        bool CloneWrapMetrics(const ParagraphShape& source, SArena* arena, size_t budget, ParagraphShape* outShape)
        {
            const size_t unitBytes = (size_t)source.WrapUnitCount * sizeof(WrapUnit);
            const size_t flagBytes = WrapUnitFlagBytes(source.WrapUnitCount);
            size_t projected = ProjectAllocation(arena->Used, unitBytes, alignof(WrapUnit));
            projected = ProjectAllocation(projected, flagBytes, alignof(u8));
            if (projected > budget)
            {
                return false;
            }
            outShape->WrapUnits = CloneArray(arena, source.WrapUnits, source.WrapUnitCount);
            outShape->WrapFlags = CloneArray(arena, source.WrapFlags, flagBytes);
            outShape->WrapUnitCount = source.WrapUnitCount;
            outShape->InitialCaret = source.InitialCaret;
            outShape->HasMetrics = true;
            return true;
        }

        bool RetainFullShape(Run* run, size_t* used, ParagraphShape* outShape)
        {
            if (used)
            {
                const size_t bytes = run->Storage->Arena.Used
                    + (run->VisualClusters ? 0 : (size_t)run->Shaped.ClusterCount * sizeof(u32));
                if (bytes > FullShapeMemoryBudget - *used) return false;
                *used += bytes;
            }
            outShape->Retained = run;
            Internal::AddRef(run);
            return true;
        }

        Layout* CreateLayout(SArena* arena, Paragraph* paragraphs, u32 paragraphCount, f32 lineHeight, const SChar* text,
            const SChar* fontFamily, u16 fontSize, u16 styleFlags)
        {
            Layout* layout = SArena_PushAndZeroStruct(arena, Layout);
            layout->Paragraphs = paragraphs;
            layout->ParagraphCount = paragraphCount;
            layout->LineHeight = lineHeight;
            u32 lineCount = 0;
            for (u32 i = 0; i < paragraphCount; i++) lineCount += paragraphs[i].LineCount;
            layout->Lines = (Line*)SArena_Alloc(arena, sizeof(Line) * max(lineCount, 1u), alignof(Line));
            layout->LineCount = lineCount;
            layout->Text = text;
            layout->TextLength = paragraphCount ? paragraphs[paragraphCount - 1].Start + paragraphs[paragraphCount - 1].Length : 0;
            layout->FontFamily = fontFamily;
            layout->FontSize = fontSize;
            layout->StyleFlags = styleFlags;
            u32 written = 0;
            for (u32 i = 0; i < paragraphCount; i++)
            {
                const Paragraph& paragraph = paragraphs[i];
                for (u32 j = 0; j < paragraph.LineCount; j++)
                {
                    Line line = paragraph.Lines[j];
                    line.Start += paragraph.Start;
                    line.ParagraphIndex = i;
                    layout->Lines[written++] = line;
                }
                layout->ContentWidth = max(layout->ContentWidth, paragraph.ContentWidth);
            }
            return layout;
        }

        void ReleaseShapes(ParagraphShape* shapes, u32 count)
        {
            if (!shapes) return;
            for (u32 i = 0; i < count; i++)
            {
                Internal::ReleaseRun(shapes[i].Retained);
                shapes[i] = {};
            }
        }

        bool RewrapWidth(State* cache, SArena* scratch, const SChar* text, u32 length, f32 wrapWidth)
        {
            text = NormalizeText(text, &length);
            Paragraph* previous = cache->Paragraphs;
            const u32 count = cache->ParagraphCount;
            for (u32 i = 0; i < count; i++)
            {
                if (!previous[i].Shape || !previous[i].Shape->HasMetrics) return false;
            }

            const u8 oldLayoutIndex = cache->LayoutArenaIndex;
            const u8 nextLayoutIndex = oldLayoutIndex ^ 1;
            SArena* layoutArena = WorkingArena(cache, &cache->LayoutArenas[nextLayoutIndex], true);

            const u8 oldWrapIndex = cache->WrapArenaIndex;
            const u8 nextWrapIndex = oldWrapIndex ^ 1;
            SArena* wrapArena = WorkingArena(cache, &cache->WrapArenas[nextWrapIndex], true);

            Paragraph* paragraphs = (Paragraph*)SArena_Alloc(layoutArena, (size_t)count * sizeof(Paragraph), alignof(Paragraph));
            memset(paragraphs, 0, (size_t)count * sizeof(Paragraph));

            for (u32 i = 0; i < count; i++)
            {
                paragraphs[i].Start = previous[i].Start;
                paragraphs[i].Length = previous[i].Length;
                paragraphs[i].Hash = previous[i].Hash;
                paragraphs[i].Shape = previous[i].Shape;
                WrapParagraph(&paragraphs[i], wrapArena, scratch, wrapWidth, *paragraphs[i].Shape, BreaksWords(cache));
            }

            Layout* layout = CreateLayout(layoutArena, paragraphs, count, cache->Current->LineHeight, text, cache->FontFamily,
                cache->FontSize, cache->StyleFlags);

            cache->Paragraphs = paragraphs;
            cache->ParagraphCount = count;
            cache->Current = layout;
            cache->LayoutArenaIndex = nextLayoutIndex;
            cache->WrapArenaIndex = nextWrapIndex;

            SArena* oldWrapArena = &cache->WrapArenas[oldWrapIndex];
            if (oldWrapArena->Base) SArena_Reset(oldWrapArena);
            SArena* oldLayoutArena = &cache->LayoutArenas[oldLayoutIndex];
            if (oldLayoutArena->Base) SArena_Reset(oldLayoutArena);
            return true;
        }

        void Rebuild(State* cache, SArena* scratch, const SChar* text, u32 length, f32 wrapWidth, const SChar* fontFamily, u16 fontSize,
            u16 styleFlags, bool shapeUsable, bool linesUsable)
        {
            const Renderer::FontMetrics metrics = Renderer::MeasureFontMetrics(fontFamily, fontSize, styleFlags);
            text = NormalizeText(text, &length);

            Paragraph* ownedPrevious = cache->Paragraphs;
            const u32 ownedPreviousCount = cache->ParagraphCount;
            ParagraphShape* ownedPreviousShapes = cache->Shapes;
            Paragraph* previous = shapeUsable ? ownedPrevious : nullptr;
            const u32 previousCount = shapeUsable ? ownedPreviousCount : 0;

            const u8 oldLayoutIndex = cache->LayoutArenaIndex;
            const u8 nextLayoutIndex = cache->LayoutArenaIndex ^ 1;
            SArena* layoutArena = WorkingArena(cache, &cache->LayoutArenas[nextLayoutIndex], true);

            const u32 count = CountParagraphs(text, length);
            Paragraph* paragraphs = (Paragraph*)SArena_Alloc(layoutArena, (size_t)count * sizeof(Paragraph), alignof(Paragraph));
            memset(paragraphs, 0, (size_t)count * sizeof(Paragraph));

            const u8 oldMetricIndex = cache->MetricArenaIndex;
            const u8 nextMetricIndex = oldMetricIndex ^ 1;
            SArena* nextMetricArena = WorkingArena(cache, &cache->MetricArenas[nextMetricIndex], true);
            ParagraphShape* shapes =
                (ParagraphShape*)SArena_Alloc(nextMetricArena, (size_t)count * sizeof(ParagraphShape), alignof(ParagraphShape));
            memset(shapes, 0, (size_t)count * sizeof(ParagraphShape));
            InitializeParagraphs(text, length, paragraphs, shapes, count);
            // The budget is for the wrap metrics cloned below, not the paragraph array before them.
            const size_t metricBudget = cache->TransientArena ? SIZE_MAX : nextMetricArena->Used + ReflowMetricMemoryBudget;

            const Paragraph** sources = (const Paragraph**)SArena_Alloc(scratch, (size_t)count * sizeof(Paragraph*), alignof(Paragraph*));
            memset(sources, 0, (size_t)count * sizeof(Paragraph*));

            u32 prefix = 0;
            while (prefix < count && prefix < previousCount && previous[prefix].Start == paragraphs[prefix].Start
                   && previous[prefix].Hash == paragraphs[prefix].Hash)
            {
                sources[prefix] = &previous[prefix];
                prefix++;
            }

            u32 suffix = 0;
            while (suffix < count - prefix && suffix < previousCount - prefix
                   && previous[previousCount - 1 - suffix].Hash == paragraphs[count - 1 - suffix].Hash)
            {
                sources[count - 1 - suffix] = &previous[previousCount - 1 - suffix];
                suffix++;
            }

            if (linesUsable)
            {
                for (u32 i = 0; i < count; i++)
                {
                    if (!sources[i]) continue;
                    paragraphs[i].Lines = sources[i]->Lines;
                    paragraphs[i].LineCount = sources[i]->LineCount;
                    paragraphs[i].ContentWidth = sources[i]->ContentWidth;
                }
            }

            SArena* wrapArena = WorkingArena(cache, &cache->WrapArenas[cache->WrapArenaIndex]);
            const size_t liveWrapBytes = LiveWrapBytes(paragraphs, count);
            if (!cache->TransientArena && wrapArena->Used > c_wrapArenaFloor && wrapArena->Used > liveWrapBytes * 4)
            {
                const u8 nextWrapIndex = cache->WrapArenaIndex ^ 1;
                SArena* nextWrap = WorkingArena(cache, &cache->WrapArenas[nextWrapIndex], true);
                for (u32 i = 0; i < count; i++)
                {
                    if (!paragraphs[i].Lines) continue;
                    Line* moved = (Line*)SArena_Alloc(nextWrap, (size_t)paragraphs[i].LineCount * sizeof(Line), alignof(Line));
                    memcpy(moved, paragraphs[i].Lines, (size_t)paragraphs[i].LineCount * sizeof(Line));
                    paragraphs[i].Lines = moved;
                }
                SArena_Reset(wrapArena);
                cache->WrapArenaIndex = nextWrapIndex;
                wrapArena = nextWrap;
            }

            size_t fullShapeBytes = 0;

            ParagraphShape* analyzed =
                (ParagraphShape*)SArena_Alloc(scratch, (size_t)count * sizeof(ParagraphShape), alignof(ParagraphShape));
            memset(analyzed, 0, (size_t)count * sizeof(ParagraphShape));

            for (u32 i = 0; i < count; i++)
            {
                const Paragraph* source = sources[i];
                const bool sourceHasMetrics = source && source->Shape && source->Shape->HasMetrics;
                if (sourceHasMetrics || (source && paragraphs[i].Lines))
                {
                    continue;
                }
                AnalyzeParagraph(cache, scratch, text + paragraphs[i].Start, paragraphs[i].Length, fontFamily, fontSize, styleFlags,
                    &analyzed[i]);
            }

            u32* retentionOrder = (u32*)SArena_Alloc(scratch, (size_t)count * sizeof(u32), alignof(u32));
            u32 ordered = 0;
            for (u32 i = 0; i < count; i++)
            {
                if (analyzed[i].Retained) retentionOrder[ordered++] = i;
            }
            for (u32 i = 0; i < count; i++)
            {
                if (!analyzed[i].Retained) retentionOrder[ordered++] = i;
            }

            for (u32 orderIndex = 0; orderIndex < ordered; orderIndex++)
            {
                const u32 i = retentionOrder[orderIndex];
                const ParagraphShape* metrics = analyzed[i].HasMetrics ? &analyzed[i] : (sources[i] ? sources[i]->Shape : nullptr);
                if (!metrics || !metrics->HasMetrics) continue;
                CloneWrapMetrics(*metrics, nextMetricArena, metricBudget, &shapes[i]);
            }

            for (u32 i = 0; i < count; i++)
            {
                if (paragraphs[i].Lines) continue;
                const ParagraphShape* metrics = analyzed[i].HasMetrics ? &analyzed[i] : (sources[i] ? sources[i]->Shape : nullptr);
                if (!metrics || !metrics->HasMetrics) continue;
                WrapParagraph(&paragraphs[i], wrapArena, scratch, wrapWidth, *metrics, BreaksWords(cache));
            }

            for (u32 orderIndex = 0; orderIndex < ordered; orderIndex++)
            {
                const u32 i = retentionOrder[orderIndex];
                ParagraphShape* sourceShape = analyzed[i].Retained ? &analyzed[i] : (sources[i] ? sources[i]->Shape : nullptr);
                if (!sourceShape || !sourceShape->Retained) continue;
                RetainFullShape(sourceShape->Retained, cache->TransientArena ? nullptr : &fullShapeBytes, &shapes[i]);
            }

            Layout* layout =
                CreateLayout(layoutArena, paragraphs, count, metrics.LineHeight, text, fontFamily, fontSize, styleFlags);

            cache->Paragraphs = paragraphs;
            cache->ParagraphCount = count;
            cache->Shapes = shapes;
            cache->Current = layout;
            cache->LayoutArenaIndex = nextLayoutIndex;
            cache->MetricArenaIndex = nextMetricIndex;
            cache->FullShapeBytes = cache->TransientArena && cache->RetainedStorage
                ? cache->RetainedStorage->Arena.Used : fullShapeBytes;

            ReleaseShapes(analyzed, count);
            ReleaseShapes(ownedPreviousShapes, ownedPreviousCount);

            SArena* oldMetricArena = &cache->MetricArenas[oldMetricIndex];
            if (oldMetricArena->Base) SArena_ResetAndDecommit(oldMetricArena);
            if (!cache->TransientArena) SArena_DecommitAbove(nextMetricArena, nextMetricArena->Used);

            SArena* oldLayoutArena = &cache->LayoutArenas[oldLayoutIndex];
            if (oldLayoutArena->Base) SArena_Reset(oldLayoutArena);
        }
    }

    const Layout* ResolveLayout(State* cache, SArena* scratch, f32 wrapWidth, const SChar* fontFamily, u16 fontSize, u16 styleFlags)
    {
        if (!cache || !scratch) return nullptr;
        S_FAIL_IF(cache->TransientArena == scratch);
        const SString content = GetText(cache);
        const SChar* text = content.Data->Base;
        const u32 length = content.Data->Length;
        const u32 revision = SString_Revision(content);
        const u32 metricsGeneration = Renderer::GlyphAtlas::GetMetricsGeneration();
        const bool sameText =
            !cache->LayoutInvalid && cache->Current && cache->Current->TextLength == length
            && cache->Current->Text == text && cache->TextRevision == revision;
        const bool sameFont = cache->FontFamily == fontFamily
            || (cache->FontFamily && fontFamily && SStr_Compare(cache->FontFamily, fontFamily) == 0);
        const bool sameShape = sameFont && cache->FontSize == fontSize && cache->StyleFlags == styleFlags
                               && cache->MetricsGeneration == metricsGeneration;
        const bool sameWrap = cache->WrapWidth == wrapWidth;

        if (sameText && sameShape && sameWrap) return cache->Current;

        if (!sameFont)
        {
            SArena* arena = WorkingArena(cache, &cache->FontArena, true);
            if (fontFamily)
            {
                const size_t bytes = (SStr_Length(fontFamily) + 1) * sizeof(SChar);
                SChar* copy = (SChar*)SArena_Alloc(arena, bytes, alignof(SChar));
                memcpy(copy, fontFamily, bytes);
                cache->FontFamily = copy;
            }
            else cache->FontFamily = nullptr;
        }
        fontFamily = cache->FontFamily;
        const size_t scratchMark = scratch->Used;
        const bool widthOnly = sameText && sameShape && !sameWrap;
        const bool rewrapped = widthOnly && RewrapWidth(cache, scratch, text, length, wrapWidth);
        if (!rewrapped)
        {
            Rebuild(cache, scratch, text, length, wrapWidth, fontFamily, fontSize, styleFlags, sameShape && cache->Current != nullptr,
                sameShape && sameWrap && cache->Current != nullptr);
        }
        SArena_Restore(scratch, scratchMark);

        cache->TextRevision = revision;
        cache->LayoutInvalid = false;
        cache->WrapWidth = wrapWidth;
        cache->FontFamily = fontFamily;
        cache->FontSize = fontSize;
        cache->StyleFlags = styleFlags;
        cache->MetricsGeneration = metricsGeneration;
        return cache->Current;
    }

    namespace
    {
        struct ShapedRangeLease
        {
            ShapedRange Range = {};
            PreparedLines Prepared = {};
        };

        bool AcquireShapedRange(const Layout* layout, u32 lineIndex, const PreparedLines* prepared, ShapedRangeLease* lease)
        {
            *lease = {};
            if (GetShapedRange(layout, lineIndex, prepared, &lease->Range))
            {
                return true;
            }

            PrepareLines(layout, lineIndex, lineIndex + 1, &lease->Prepared);
            return GetShapedRange(layout, lineIndex, &lease->Prepared, &lease->Range);
        }

        void ReleaseShapedRange(ShapedRangeLease* lease)
        {
            ReleasePreparedLines(&lease->Prepared);
            *lease = {};
        }
    }

    const Layout* Wrap(SArena* dest, SArena* scratch, const SChar* text, u32 length, f32 wrapWidth, const SChar* fontFamily, u16 fontSize,
        u16 styleFlags)
    {
        S_FAIL_IF(!dest);
        S_FAIL_IF(!scratch);
        S_FAIL_IF(dest == scratch);

        text = NormalizeText(text, &length);
        State* state = Internal::MakeTransientState(dest);
        SetText(state, text, length);
        ResolveLayout(state, scratch, wrapWidth, fontFamily, fontSize, styleFlags);
        state->Current->TemporaryOwner = state;
        return state->Current;
    }

    const Layout* Wrap(SArena* dest, SArena* scratch, SString text, f32 wrapWidth, const SChar* fontFamily, u16 fontSize, u16 styleFlags)
    {
        if (!text.Data) return Wrap(dest, scratch, nullptr, 0, wrapWidth, fontFamily, fontSize, styleFlags);
        return Wrap(dest, scratch, text.Data->Base, text.Data->Length, wrapWidth, fontFamily, fontSize, styleFlags);
    }

    void ReleaseLayout(const Layout* layout)
    {
        if (layout) ReleaseState(layout->TemporaryOwner);
    }

    f32 UnwrappedContentWidth(const Layout* layout)
    {
        f32 width = 0.0f;
        if (layout)
            for (u32 i = 0; i < layout->ParagraphCount; i++)
            {
                const ParagraphShape* shape = layout->Paragraphs[i].Shape;
                if (shape && shape->Retained) width = max(width, shape->Retained->Shaped.Width);
                else if (shape && shape->WrapUnitCount)
                    width = max(width, fabsf(shape->WrapUnits[shape->WrapUnitCount - 1].BoundaryX - shape->InitialCaret));
            }
        return width;
    }

    void Internal::ReleaseLayoutStorage(State* cache)
    {
        if (!cache) return;
        ReleaseShapes(cache->Shapes, cache->ParagraphCount);
        for (auto& arena : cache->WrapArenas)
            if (arena.Base) SArena_Release(&arena);
        for (auto& arena : cache->MetricArenas)
            if (arena.Base) SArena_Release(&arena);
        for (auto& arena : cache->LayoutArenas)
            if (arena.Base) SArena_Release(&arena);
        cache->Shapes = nullptr;
        cache->Current = nullptr;
        cache->Paragraphs = nullptr;
        cache->ParagraphCount = 0;
        cache->FullShapeBytes = 0;
    }

    u32 LineIndexFromIndex(const Layout* layout, u32 index)
    {
        if (!layout || layout->LineCount == 0) return 0;
        u32 low = 0;
        u32 high = layout->LineCount - 1;
        while (low < high)
        {
            const u32 mid = (low + high + 1) / 2;
            if (index >= layout->Lines[mid].Start) low = mid;
            else high = mid - 1;
        }
        return low;
    }

    u32 LineStart(const Layout* layout, u32 lineIndex)
    {
        return layout && lineIndex < layout->LineCount ? layout->Lines[lineIndex].Start : 0;
    }

    u32 LineEnd(const Layout* layout, u32 lineIndex)
    {
        if (!layout || lineIndex >= layout->LineCount) return 0;
        return layout->Lines[lineIndex].Start + layout->Lines[lineIndex].Length;
    }

    void PrepareLines(const Layout* layout, u32 firstLine, u32 lastLine, PreparedLines* outPrepared,
        Renderer::TextOverflow overflow)
    {
        if (!outPrepared) return;
        *outPrepared = {};
        if (!layout || layout->LineCount == 0) return;

        firstLine = min(firstLine, layout->LineCount);
        lastLine = max(firstLine, min(lastLine, layout->LineCount));
        const u32 lineCount = lastLine - firstLine;

        outPrepared->Layout = layout;
        outPrepared->FirstLine = firstLine;
        outPrepared->LineCount = lineCount;
        Run* temporary = nullptr;
        u32 temporaryParagraph = UINT32_MAX;
        for (u32 i = firstLine; i < lastLine; i++)
        {
            const Line& line = layout->Lines[i];
            if (line.ParagraphIndex >= layout->ParagraphCount) continue;
            const Paragraph& paragraph = layout->Paragraphs[line.ParagraphIndex];
            Run* run = paragraph.Shape ? paragraph.Shape->Retained : nullptr;
            if (!run)
            {
                if (temporaryParagraph != line.ParagraphIndex)
                {
                    Internal::ReleaseRun(temporary);
                    temporary = Internal::MakeRun(ShapeRequestFor(layout->Text + paragraph.Start,
                        paragraph.Length, layout->FontFamily, layout->FontSize, layout->StyleFlags));
                    temporaryParagraph = line.ParagraphIndex;
                }
                run = temporary;
            }
            PreparedRange* lease = PrepareRange(run, line.Start - paragraph.Start, line.Length, overflow);
            if (!lease) continue;
            if (!outPrepared->Leases)
            {
                const size_t bytes = (size_t)lineCount * sizeof(PreparedRange*);
                outPrepared->Leases = (PreparedRange**)Internal::AllocateLease(run->Storage, bytes);
                memset(outPrepared->Leases, 0, bytes);
            }
            outPrepared->Leases[i - firstLine] = lease;
        }
        Internal::ReleaseRun(temporary);
    }

    void ReleasePreparedLines(PreparedLines* prepared)
    {
        if (!prepared) return;
        if (prepared->Leases)
        {
            for (u32 i = 0; i < prepared->LineCount; ++i)
                ReleasePreparedRange(prepared->Leases[i]);
            Internal::ReleaseLease(prepared->Leases);
        }
        *prepared = {};
    }

    bool GetShapedRange(const Layout* layout, u32 lineIndex, const PreparedLines* prepared, ShapedRange* outRange)
    {
        if (!outRange) return false;
        if (prepared && prepared->Layout == layout && lineIndex >= prepared->FirstLine
            && lineIndex - prepared->FirstLine < prepared->LineCount)
        {
            const auto* lease = prepared->Leases ? prepared->Leases[lineIndex - prepared->FirstLine] : nullptr;
            if (!lease) return false;
            *outRange = lease->View;
            return true;
        }
        if (!layout || lineIndex >= layout->LineCount) return false;
        const Line& line = layout->Lines[lineIndex];
        if (line.ParagraphIndex >= layout->ParagraphCount) return false;
        const Paragraph& paragraph = layout->Paragraphs[line.ParagraphIndex];
        Run* run = paragraph.Shape ? paragraph.Shape->Retained : nullptr;
        if (!run) return false;
        const u32 start = line.Start - paragraph.Start;
        *outRange = Internal::PrepareGeometry(run, start, line.Length);
        return true;
    }

    f32 XFromIndex(const ShapedRange& range, u32 lineOffset)
    {
        if (!range.Text || !range.Text->Shaped.CaretOffsets) return 0.0f;
        const u32 position = min(range.Text->Shaped.TextLength, range.Start + min(lineOffset, range.Length));
        return max(0.0f, min(range.Width, range.Text->Shaped.CaretOffsets[position] - range.Left));
    }

    Caret CaretFromIndex(const Layout* layout, u32 index, const PreparedLines* prepared)
    {
        Caret caret = {};
        if (!layout || layout->LineCount == 0) return caret;
        caret.LineIndex = LineIndexFromIndex(layout, index);
        const Line& line = layout->Lines[caret.LineIndex];
        if (line.Length == 0) return caret;

        ShapedRangeLease lease = {};
        if (AcquireShapedRange(layout, caret.LineIndex, prepared, &lease))
        {
            const u32 offset = min(index, line.Start + line.Length) - line.Start;
            caret.X = XFromIndex(lease.Range, offset);
        }
        ReleaseShapedRange(&lease);
        return caret;
    }

    u32 Internal::CaretStop(const Layout* layout, u32 index, bool forward, u32 fallback)
    {
        if (!layout || layout->LineCount == 0) return fallback;
        u32 lineIndex = LineIndexFromIndex(layout, index);
        if (!forward && lineIndex > 0 && layout->Lines[lineIndex].Start == index) lineIndex--;
        const Line& line = layout->Lines[lineIndex];
        const u32 lineEnd = line.Start + line.Length;
        if (forward ? (index < line.Start || index >= lineEnd) : (index <= line.Start || index > lineEnd)) return fallback;

        const u32 paragraphStart = layout->Paragraphs[line.ParagraphIndex].Start;
        const u32 position = index - paragraphStart;
        const u32 low = line.Start - paragraphStart;
        const u32 high = lineEnd - paragraphStart;
        u32 result = fallback;
        ShapedRangeLease lease = {};
        if (AcquireShapedRange(layout, lineIndex, nullptr, &lease) && lease.Range.Text)
        {
            const u32 stop = forward ? min(NextBoundary(*lease.Range.Text, position), high) : max(BoundaryBefore(*lease.Range.Text, position - 1), low);
            if (forward ? stop > position : stop < position) result = paragraphStart + stop;
        }
        ReleaseShapedRange(&lease);
        return result;
    }

    u32 IndexFromLineX(const Layout* layout, u32 lineIndex, f32 x, const PreparedLines* prepared)
    {
        if (!layout || layout->LineCount == 0) return 0;
        const u32 clamped = min(lineIndex, layout->LineCount - 1);
        const Line& line = layout->Lines[clamped];
        if (line.Length == 0) return line.Start;

        u32 result = line.Start;
        ShapedRangeLease lease = {};
        if (AcquireShapedRange(layout, clamped, prepared, &lease))
        {
            const u32 offset = HitTest(*lease.Range.Text, lease.Range.Start, lease.Range.Length, max(x, 0.0f));
            result = layout->Paragraphs[line.ParagraphIndex].Start + offset;
        }
        ReleaseShapedRange(&lease);
        return result;
    }

}
