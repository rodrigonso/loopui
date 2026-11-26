// ── Compose compute shader ──────────────────────────────────────
// Matches WinUI 3 AcrylicBrush effect chain, with an optional saturation step first:
//   1. Saturation boost on blurred backdrop (MaterialStyle::SaturationBoost; 1 = none, as WinUI)
//   2. Luminosity blend: backdrop hue and chroma, luminosity color's luminosity
//   3. Color blend: tint hue and chroma, layer-1 luminosity
// The blends are the W3C non-separable modes Direct2D's BlendEffect uses (SetLum/ClipColor).
// They shift a colour along its luminosity while keeping its chroma, so a near-black
// backdrop stays neutral. HSL instead keeps saturation, which is chroma / lightness:
// near black a one-step change in the backdrop swung it to a vivid colour.
// Luminosity / tint params are precomputed on CPU (Renderer::ComputeComposeConstants).
// Output is opaque RGBA; the quad PS applies the grain texture and
// rounded-corner mask (see shadingType == 6 in d3d11_renderer.cpp).

cbuffer ComposeParams : register(b0)
{
    float4 TintColor;        // rgb = tint [0,1], a = tint opacity
    float TintLuminosity;    // the tint's W3C luminosity
    float LuminosityOpacity; // resolved by Renderer::DrawMaterial
    float SaturationBoost;   // 1 = none
    int2 TextureSize;
    int2 _pad;
};

Texture2D<float4> InputTexture : register(t0);
RWTexture2D<float4> OutputTexture : register(u0);

float Lum(float3 c) { return dot(c, float3(0.3, 0.59, 0.11)); }

float3 ClipColor(float3 c)
{
    float l = Lum(c);
    float n = min(min(c.r, c.g), c.b);
    float x = max(max(c.r, c.g), c.b);
    if (n < 0.0) c = l + (c - l) * l / max(l - n, 1e-6);
    if (x > 1.0) c = l + (c - l) * (1.0 - l) / max(x - l, 1e-6);
    return c;
}

float3 SetLum(float3 c, float l) { return ClipColor(c + (l - Lum(c))); }

[numthreads(16, 16, 1)] void main(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= (uint)TextureSize.x || id.y >= (uint)TextureSize.y) return;

    int2 coord = int2(id.xy);
    float3 blurred = InputTexture[coord].rgb;

    // Optional saturation boost on the blurred backdrop, around its luminosity.
    float3 boosted = saturate(lerp(Lum(blurred).xxx, blurred, SaturationBoost));

    // Step 1: Luminosity blend (fg = luminosity color, bg = boosted backdrop).
    float3 layer1 = lerp(boosted, SetLum(boosted, TintLuminosity), LuminosityOpacity);

    // Step 2: Color blend (fg = tint, bg = layer1).
    float3 result = lerp(layer1, SetLum(TintColor.rgb, Lum(layer1)), TintColor.a);

    OutputTexture[coord] = float4(saturate(result), 1.0);
}