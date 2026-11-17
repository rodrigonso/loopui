// ── Kawase blur compute shader ──────────────────────────────────
// Iterative 4-tap bilinear kernel. Dispatched N times (ping-pong)
// with increasing offsets to approximate a wide Gaussian blur.
// ~5 bilinear fetches/pixel/iteration vs ~2×(2R+1) point fetches
// for a separable Gaussian of radius R.

cbuffer KawaseParams : register(b0)
{
    float2 TexelSize; // 1 / ALLOCATED texture size (SampleLevel normalizes against it)
    int2 TextureSize; // content size this frame (dispatch bounds)
    float Offset;
    float2 ContentUVMax; // centre of the last content texel, in UV space
};

SamplerState BilinearClamp : register(s0);
Texture2D<float4> InputTexture : register(t0);
RWTexture2D<float4> OutputTexture : register(u0);

[numthreads(16, 16, 1)] void main(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= (uint)TextureSize.x || id.y >= (uint)TextureSize.y) return;

    float2 uv = (float2(id.xy) + 0.5) * TexelSize;
    float2 d = (Offset + 0.5) * TexelSize;

    // The blur textures are over-allocated (grow-on-demand with shrink
    // hysteresis), so content occupies only the top-left TextureSize region.
    // Confine every tap to it: the area beyond holds stale pixels from when
    // the surface was larger, and bleeding those in reads as ghosted text.
    float2 lo = 0.5 * TexelSize;
    float2 hi = ContentUVMax;

    float4 sum = InputTexture.SampleLevel(BilinearClamp, clamp(uv + float2(-d.x, -d.y), lo, hi), 0)
                 + InputTexture.SampleLevel(BilinearClamp, clamp(uv + float2(d.x, -d.y), lo, hi), 0)
                 + InputTexture.SampleLevel(BilinearClamp, clamp(uv + float2(-d.x, d.y), lo, hi), 0)
                 + InputTexture.SampleLevel(BilinearClamp, clamp(uv + float2(d.x, d.y), lo, hi), 0);

    OutputTexture[id.xy] = sum * 0.25;
}
