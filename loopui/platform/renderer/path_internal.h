#pragma once
#include "loopui/platform/renderer/path.h"

namespace Renderer::PathInternal
{
    struct MeshVertex
    {
        f32 X;
        f32 Y;
        u32 Color;
        // Set when the path is recorded (DrawListAppendPath); tessellation leaves it 0.
        u32 ClipIndex;
    };

    struct MeshBlock
    {
        MeshVertex* Vertices = nullptr;
        u32* Indices = nullptr;
        u32 VertexBase = 0;
        u32 IndexBase = 0;
        u32 VertexCapacity = 0;
        u32 IndexCapacity = 0;
    };

    struct MeshWriter
    {
        SArray<MeshVertex>* Vertices = nullptr;
        SArray<u32>* Indices = nullptr;
        u32 VertexStart = 0;
        u32 IndexStart = 0;
        bool Failed = false;

        MeshWriter(SArray<MeshVertex>* vertices, SArray<u32>* indices);

        bool EnsureAdditional(u32 vertexCount, u32 indexCount);
        bool Reserve(u32 vertexCapacity, u32 indexCapacity, MeshBlock* block);
        bool Commit(const MeshBlock& block, u32 vertexCount, u32 indexCount);
        bool Allocate(u32 vertexCount, u32 indexCount, MeshBlock* block);
        void Rollback();

        u32 WrittenVertexCount() const;
        u32 WrittenIndexCount() const;
    };

    bool Tessellate(SArena* arena, PathView path, const PathStyle& style, const Matrix3x2& transform, f32 dpiScale, f32 opacity,
        Rect32 physicalClip, MeshWriter* writer);
}
