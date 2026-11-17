#include "loopui/pch.h"
#include "loopui/platform/renderer/text_shaper.h"
#include "loopui/core/perf.h"

namespace Renderer::Text
{
    namespace
    {
        u32 LogicalClusterLowerBound(const ShapedText& text, u32 position)
        {
            if (!text.LogicalClusters) return 0;
            u32 low = 0;
            u32 high = text.ClusterCount;
            while (low < high)
            {
                const u32 mid = low + (high - low) / 2;
                const ShapedCluster& cluster = text.Clusters[text.LogicalClusters[mid]];
                if (cluster.TextStart + cluster.TextLength <= position) low = mid + 1;
                else high = mid;
            }
            return low;
        }

        const ShapedCluster& LogicalClusterAt(const ShapedText& text, u32 logicalIndex)
        {
            const u32 clusterIndex = text.LogicalClusters ? text.LogicalClusters[logicalIndex] : logicalIndex;
            return text.Clusters[clusterIndex];
        }

        u32 ClusterEnd(const ShapedText& text, const ShapedCluster& cluster)
        {
            return min(text.TextLength, cluster.TextStart + cluster.TextLength);
        }

        u32 HitTestPosition(const ShapedText& text, u32 start, u32 end, f32 position)
        {
            const ShapedCluster* leftmost = nullptr;
            const ShapedCluster* rightmost = nullptr;
            const ShapedCluster* hit = nullptr;

            const u32 first = LogicalClusterLowerBound(text, start);
            for (u32 logicalIndex = first; logicalIndex < text.ClusterCount; logicalIndex++)
            {
                const ShapedCluster& cluster = LogicalClusterAt(text, logicalIndex);
                const u32 clusterEnd = ClusterEnd(text, cluster);
                if (text.LogicalClusters && cluster.TextStart >= end) break;
                if (clusterEnd <= start || cluster.TextStart >= end) continue;

                if (!leftmost || cluster.X < leftmost->X) leftmost = &cluster;
                if (!rightmost || cluster.X + cluster.Advance > rightmost->X + rightmost->Advance)
                {
                    rightmost = &cluster;
                }
                if (!hit && position >= cluster.X && position < cluster.X + cluster.Advance)
                {
                    hit = &cluster;
                }
            }

            if (!leftmost || !rightmost) return start;
            if (position <= leftmost->X)
            {
                const u32 boundary = (leftmost->BidiLevel & 1) ? ClusterEnd(text, *leftmost) : leftmost->TextStart;
                return max(start, min(boundary, end));
            }
            if (position >= rightmost->X + rightmost->Advance)
            {
                const u32 boundary = (rightmost->BidiLevel & 1) ? rightmost->TextStart : ClusterEnd(text, *rightmost);
                return max(start, min(boundary, end));
            }
            if (hit)
            {
                bool trailing = position >= hit->X + hit->Advance * 0.5f;
                if ((hit->BidiLevel & 1) != 0) trailing = !trailing;
                const u32 boundary = trailing ? ClusterEnd(text, *hit) : hit->TextStart;
                return max(start, min(boundary, end));
            }
            return (rightmost->BidiLevel & 1) ? start : end;
        }
    }

    bool Shape(const ShapeRequest& request, SArena* arena, ShapedText* outText)
    {
        if (!outText) return false;
        *outText = {};
        if (!arena || !request.Text || request.Length == 0) return true;
        Perf::CountText(Perf::Counter::TextRequests);
        return Backend::Shape(request, arena, outText);
    }

    void Release(ShapedText* text)
    {
        if (!text) return;
        Backend::Release(text);
        *text = {};
    }

    void ClearCache() { Backend::ClearCache(); }

    u32 HitTest(const ShapedText& text, f32 x) { return HitTestPosition(text, 0, text.TextLength, x); }

    u32 HitTestRange(const ShapedText& text, u32 start, u32 length, f32 x)
    {
        start = min(start, text.TextLength);
        const u32 end = min(text.TextLength, start + min(length, text.TextLength - start));
        if (start == end || text.ClusterCount == 0) return start;

        f32 left = 0.0f;
        f32 right = 0.0f;
        RangeBounds(text, start, end - start, &left, &right);
        return HitTestPosition(text, start, end, left + max(x, 0.0f));
    }

    void MeasureCaretOffsets(const ShapedText& text, const u32* positions, u32 positionCount, f32* outOffsets)
    {
        if (!positions || !outOffsets) return;
        for (u32 i = 0; i < positionCount; i++)
        {
            u32 position = min(positions[i], text.TextLength);
            outOffsets[i] = text.CaretOffsets ? text.CaretOffsets[position] : 0.0f;
        }
    }

    void RangeBounds(const ShapedText& text, u32 start, u32 length, f32* outLeft, f32* outRight)
    {
        if (!outLeft || !outRight) return;

        start = min(start, text.TextLength);
        const u32 end = min(text.TextLength, start + min(length, text.TextLength - start));
        f32 left = text.CaretOffsets ? text.CaretOffsets[start] : 0.0f;
        f32 right = text.CaretOffsets ? text.CaretOffsets[end] : left;
        if (right < left)
        {
            const f32 swap = left;
            left = right;
            right = swap;
        }

        bool found = false;
        const u32 first = LogicalClusterLowerBound(text, start);
        for (u32 logicalIndex = first; logicalIndex < text.ClusterCount; logicalIndex++)
        {
            const ShapedCluster& cluster = LogicalClusterAt(text, logicalIndex);
            const u32 clusterEnd = ClusterEnd(text, cluster);
            if (text.LogicalClusters && cluster.TextStart >= end) break;
            if (clusterEnd <= start || cluster.TextStart >= end) continue;
            left = found ? min(left, cluster.X) : cluster.X;
            right = found ? max(right, cluster.X + cluster.Advance) : cluster.X + cluster.Advance;
            found = true;
        }

        *outLeft = left;
        *outRight = max(left, right);
    }

}
