// ── Downscale compute shader ────────────────────────────────────
// 4×4 box-average downsample to ¼ resolution.

cbuffer DownscaleParams : register(b0)
{
    int2 SrcSize;
    int2 DstSize;
};

Texture2D<float4> InputTexture : register(t0);
RWTexture2D<float4> OutputTexture : register(u0);

[numthreads(16, 16, 1)] void main(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= (uint)DstSize.x || id.y >= (uint)DstSize.y) return;

    int2 base = int2(id.xy) * 4;
    float4 sum = 0;
    int count = 0;
    for (int dy = 0; dy < 4; dy++)
    {
        for (int dx = 0; dx < 4; dx++)
        {
            int2 sc = min(base + int2(dx, dy), SrcSize - int2(1, 1));
            sum += InputTexture[sc];
            count++;
        }
    }
    OutputTexture[int2(id.xy)] = sum / (float)count;
}
