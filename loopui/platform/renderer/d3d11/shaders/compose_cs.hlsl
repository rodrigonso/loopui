// ── Compose compute shader ──────────────────────────────────────
// Matches WinUI 3 AcrylicBrush effect chain:
//   1. Saturation boost (×1.25) on blurred backdrop
//   2. Luminosity blend: backdrop H+S, luminosity-color L
//   3. Color blend: tint H+S, layer-1 L
// Luminosity / tint params are precomputed on CPU (Renderer::ComputeComposeConstants).
// Output is opaque RGBA; the quad PS applies the grain texture and
// rounded-corner mask (see shadingType == 6 in d3d11_renderer.cpp).

cbuffer ComposeParams : register(b0)
{
    float4 TintColor;        // rgb = tint [0,1], a = tint opacity
    float LuminosityL;       // the tint's HSL lightness
    float LuminosityOpacity; // resolved by Renderer::DrawMaterial
    float SaturationBoost;   // 1.25
    int2 TextureSize;
    int2 _pad;
};

Texture2D<float4> InputTexture : register(t0);
RWTexture2D<float4> OutputTexture : register(u0);

float3 rgb2hsl(float3 c)
{
    float maxC = max(max(c.r, c.g), c.b);
    float minC = min(min(c.r, c.g), c.b);
    float L = 0.5 * (maxC + minC);
    float H = 0;
    float S = 0;
    float d = maxC - minC;
    if (d > 1e-5)
    {
        S = (L > 0.5) ? d / (2.0 - maxC - minC) : d / (maxC + minC);
        if (maxC == c.r) H = (c.g - c.b) / d + (c.g < c.b ? 6.0 : 0.0);
        else if (maxC == c.g) H = (c.b - c.r) / d + 2.0;
        else H = (c.r - c.g) / d + 4.0;
        H *= 1.0 / 6.0;
    }
    return float3(H, S, L);
}

float hue2rgb(float p, float q, float t)
{
    if (t < 0) t += 1;
    if (t > 1) t -= 1;
    if (t < 1.0 / 6.0) return p + (q - p) * 6 * t;
    if (t < 0.5) return q;
    if (t < 2.0 / 3.0) return p + (q - p) * (2.0 / 3.0 - t) * 6;
    return p;
}

float3 hsl2rgb(float3 hsl)
{
    if (hsl.y < 1e-5) return hsl.zzz;
    float q = (hsl.z < 0.5) ? hsl.z * (1.0 + hsl.y) : hsl.z + hsl.y - hsl.z * hsl.y;
    float p = 2.0 * hsl.z - q;
    return float3(hue2rgb(p, q, hsl.x + 1.0 / 3.0), hue2rgb(p, q, hsl.x), hue2rgb(p, q, hsl.x - 1.0 / 3.0));
}

[numthreads(16, 16, 1)] void main(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= (uint)TextureSize.x || id.y >= (uint)TextureSize.y) return;

    int2 coord = int2(id.xy);
    float3 blurred = InputTexture[coord].rgb;

    // Saturation boost on blurred backdrop (WinUI sc_saturation = 1.25).
    float3 bHSL = rgb2hsl(blurred);
    bHSL.y = saturate(bHSL.y * SaturationBoost);

    // Step 1: Luminosity blend (fg = luminosity color, bg = boosted backdrop).
    // Keeps backdrop H+S, replaces L with the luminosity color's L.
    float3 lumiBlended = hsl2rgb(float3(bHSL.x, bHSL.y, LuminosityL));
    float3 boosted = hsl2rgb(bHSL);
    float3 layer1 = lerp(boosted, lumiBlended, LuminosityOpacity);

    // Step 2: Color blend (fg = tint, bg = layer1).
    // Applies tint H+S while keeping layer1's L.
    float3 tintHSL = rgb2hsl(TintColor.rgb);
    float3 layer1HSL = rgb2hsl(layer1);
    float3 colorBlended = hsl2rgb(float3(tintHSL.x, tintHSL.y, layer1HSL.z));
    float3 result = lerp(layer1, colorBlended, TintColor.a);

    OutputTexture[coord] = float4(saturate(result), 1.0);
}
