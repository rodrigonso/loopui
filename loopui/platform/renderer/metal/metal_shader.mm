#include "loopui/pch_platform.h"
#include <string.h>

#include "loopui/platform/logging/logger.h"
#include "loopui/platform/renderer/metal/metal_renderer.h"
#include "loopui/platform/renderer/shader_internal.h"

namespace Renderer
{
    namespace
    {
        constexpr const char c_metalPreamble[] =
            "#include <metal_stdlib>\n"
            "using namespace metal;\n"
            "\n"
            "struct _LoopUIClip\n"
            "{\n"
            "    float Left;\n"
            "    float Top;\n"
            "    float Right;\n"
            "    float Bottom;\n"
            "    float CenterX;\n"
            "    float CenterY;\n"
            "    float HalfW;\n"
            "    float HalfH;\n"
            "    float Radii[4];\n"
            "    unsigned int Mask;\n"
            "    unsigned int ParentMask;\n"
            "    unsigned int _Pad0;\n"
            "    unsigned int _Pad1;\n"
            "};\n"
            "\n"
            "struct _LoopUICustomShaderUniforms\n"
            "{\n"
            "    float ViewportW;\n"
            "    float ViewportH;\n"
            "    float Time;\n"
            "    float Scale;\n"
            "    float BackdropOriginX;\n"
            "    float BackdropOriginY;\n"
            "    float BackdropExtentW;\n"
            "    float BackdropExtentH;\n"
            "    float Opacity;\n"
            "    float _Pad0;\n"
            "    float _Pad1;\n"
            "    float _Pad2;\n"
            "    float4 Params[16];\n"
            "};\n"
            "\n"
            "struct _LoopUIFragIn\n"
            "{\n"
            "    float4 Position [[position]];\n"
            "    float2 RectUV [[user(locn0)]];\n"
            "    float2 LocalPosition [[user(locn1)]];\n"
            "    float4 Color [[user(locn2), flat]];\n"
            "    float4 Color2 [[user(locn3), flat]];\n"
            "    float4 CornerRadii [[user(locn4), flat]];\n"
            "    float2 HalfSize [[user(locn5), flat]];\n"
            "    float BorderThickness [[user(locn6), flat]];\n"
            "    uint Flags [[user(locn7), flat]];\n"
            "    float4 Extra [[user(locn8), flat]];\n"
            "    uint ClipMask [[user(locn9), flat]];\n"
            "};\n"
            "\n"
            "constexpr sampler LoopUILinearClamp(coord::normalized, address::clamp_to_edge, filter::linear, mip_filter::linear);\n"
            "constexpr sampler LoopUIPointClamp(coord::normalized, address::clamp_to_edge, filter::nearest, mip_filter::nearest);\n"
            "constexpr sampler LoopUILinearRepeat(coord::normalized, address::repeat, filter::linear, mip_filter::linear);\n"
            "constexpr sampler LoopUIPointRepeat(coord::normalized, address::repeat, filter::nearest, mip_filter::nearest);\n"
            "\n"
            "struct LoopUIShaderInput\n"
            "{\n"
            "    float2 UV;\n"
            "    float2 LocalPosition;\n"
            "    float2 Size;\n"
            "    float2 ScreenPosition;\n"
            "    float2 ViewportSize;\n"
            "    float Time;\n"
            "    float Scale;\n"
            "    float Opacity;\n"
            "    float4 Params[16];\n"
            "    float2 _BackdropOrigin;\n"
            "    float2 _BackdropExtent;\n"
            "};\n"
            "\n"
            "static inline float2 _LoopUIBackdropUV(thread const LoopUIShaderInput& input, texture2d<float> backdrop, float2 uv)\n"
            "{\n"
            "    const float2 backdropSize = max(float2(backdrop.get_width(), backdrop.get_height()), float2(1.0));\n"
            "    const float2 contentSize = max(input._BackdropExtent, float2(1.0));\n"
            "    const float2 texel = clamp(input._BackdropOrigin + uv * input.Size, float2(0.5), max(contentSize - 0.5, float2(0.5)));\n"
            "    return texel / backdropSize;\n"
            "}\n"
            "\n"
            "static inline float4 _LoopUISampleBackdrop(thread const LoopUIShaderInput& input, texture2d<float> backdrop, sampler s, float2 uv)\n"
            "{\n"
            "    return backdrop.sample(s, _LoopUIBackdropUV(input, backdrop, uv), level(0.0));\n"
            "}\n"
            "\n"
            "#define LoopUIBackdropUV(input, uv) _LoopUIBackdropUV((input), LoopUIBackdrop, (uv))\n"
            "#define LoopUISampleBackdrop(input, uv) _LoopUISampleBackdrop((input), LoopUIBackdrop, LoopUILinearClamp, (uv))\n"
            "#define LoopUISampleBackdropPoint(input, uv) _LoopUISampleBackdrop((input), LoopUIBackdrop, LoopUIPointClamp, (uv))\n"
            "#define LoopUISampleTexture0(uv) LoopUITexture0.sample(LoopUILinearClamp, (uv))\n"
            "#define LoopUISampleTexture1(uv) LoopUITexture1.sample(LoopUILinearClamp, (uv))\n"
            "#define LoopUISampleTexture2(uv) LoopUITexture2.sample(LoopUILinearClamp, (uv))\n"
            "#define LoopUISampleTexture3(uv) LoopUITexture3.sample(LoopUILinearClamp, (uv))\n"
            "\n"
            "#define LOOPUI_SHADER_MAIN(input) \\\n"
            "    static float4 LoopUIShader(LoopUIShaderInput input, \\\n"
            "        texture2d<float> LoopUIBackdrop, \\\n"
            "        texture2d<float> LoopUITexture0, \\\n"
            "        texture2d<float> LoopUITexture1, \\\n"
            "        texture2d<float> LoopUITexture2, \\\n"
            "        texture2d<float> LoopUITexture3)\n"
            "\n"
            "#line 1\n";

        constexpr const char c_metalEpilogue[] =
            "\n"
            "static float _LoopUIRoundedBoxDistance(float2 p, float2 b, float4 r)\n"
            "{\n"
            "    const float2 pair = p.x > 0.0 ? r.yz : r.xw;\n"
            "    const float radius = p.y > 0.0 ? pair.y : pair.x;\n"
            "    const float2 q = abs(p) - b + radius;\n"
            "    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - radius;\n"
            "}\n"
            "\n"
            "static float _LoopUIClipCoverage(float2 position, uint mask, const device _LoopUIClip* clips)\n"
            "{\n"
            "    float coverage = 1.0;\n"
            "    for (uint depth = 0; mask != 0 && depth < 32u; ++depth)\n"
            "    {\n"
            "        const device _LoopUIClip& clip = clips[mask];\n"
            "        const float2 center = float2(clip.CenterX, clip.CenterY);\n"
            "        const float2 halfSize = float2(clip.HalfW, clip.HalfH);\n"
            "        const float4 radii = float4(clip.Radii[0], clip.Radii[1], clip.Radii[2], clip.Radii[3]);\n"
            "        coverage *= saturate(0.5 - _LoopUIRoundedBoxDistance(position - center, halfSize, radii));\n"
            "        mask = clip.ParentMask;\n"
            "    }\n"
            "    return coverage;\n"
            "}\n"
            "\n"
            "fragment float4 loopui_custom_fragment(\n"
            "    _LoopUIFragIn _p [[stage_in]],\n"
            "    constant _LoopUICustomShaderUniforms& _u [[buffer(2)]],\n"
            "    const device _LoopUIClip* _clips [[buffer(3)]],\n"
            "    texture2d<float> _backdrop [[texture(0)]],\n"
            "    texture2d<float> _tex0 [[texture(1)]],\n"
            "    texture2d<float> _tex1 [[texture(2)]],\n"
            "    texture2d<float> _tex2 [[texture(3)]],\n"
            "    texture2d<float> _tex3 [[texture(4)]])\n"
            "{\n"
            "    LoopUIShaderInput _in;\n"
            "    _in.UV = _p.RectUV;\n"
            "    _in.LocalPosition = _p.LocalPosition;\n"
            "    _in.Size = _p.HalfSize * 2.0;\n"
            "    _in.ScreenPosition = _p.Position.xy;\n"
            "    _in.ViewportSize = float2(_u.ViewportW, _u.ViewportH);\n"
            "    _in.Time = _u.Time;\n"
            "    _in.Scale = _u.Scale;\n"
            "    _in.Opacity = _u.Opacity;\n"
            "    for (uint _i = 0; _i < 16u; ++_i) _in.Params[_i] = _u.Params[_i];\n"
            "    _in._BackdropOrigin = float2(_u.BackdropOriginX, _u.BackdropOriginY);\n"
            "    _in._BackdropExtent = float2(_u.BackdropExtentW, _u.BackdropExtentH);\n"
            "\n"
            "    const float4 _color = LoopUIShader(_in, _backdrop, _tex0, _tex1, _tex2, _tex3);\n"
            "\n"
            "    float _rounded = 1.0;\n"
            "    if ((_p.Flags & 0x100u) == 0u)\n"
            "    {\n"
            "        const float _d = _LoopUIRoundedBoxDistance(_p.LocalPosition - _p.HalfSize, _p.HalfSize, _p.CornerRadii);\n"
            "        _rounded = 1.0 - smoothstep(-0.5, 0.5, _d);\n"
            "    }\n"
            "    const float _mask = _rounded * _LoopUIClipCoverage(_p.Position.xy, _p.ClipMask, _clips) * _u.Opacity;\n"
            "    return _color * _mask;\n"
            "}\n";

        SString Utf8ToSString(SArena* arena, const char* utf8, u32 byteCount)
        {
            if (!arena || !utf8 || byteCount == 0) return {};
            const u32 units = SStr_FromUtf8(utf8, byteCount, nullptr, 0);
            if (units == 0) return {};
            SChar* wide = SArena_PushArrayNoZero<SChar>(arena, (size_t)units + 1);
            SStr_FromUtf8(utf8, byteCount, wide, units);
            wide[units] = 0;
            return SString_FromCStr(arena, wide);
        }

        id<MTLTexture> EnsureTransparentTexture()
        {
            LoopUIMetalOwner* owner = MetalOwner();
            if (owner.TransparentTexture) return owner.TransparentTexture;

            MTLTextureDescriptor* descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                                  width:1
                                                                                                 height:1
                                                                                              mipmapped:NO];
            descriptor.usage = MTLTextureUsageShaderRead;
            descriptor.storageMode = MTLStorageModeShared;
            id<MTLTexture> texture = [owner.Device newTextureWithDescriptor:descriptor];
            if (!texture)
            {
                Log::Error("Metal renderer: could not allocate custom shader fallback texture");
                S_FAIL(S("Metal custom shader fallback texture allocation failed"));
            }
            const u32 zero = 0u;
            [texture replaceRegion:MTLRegionMake2D(0, 0, 1, 1) mipmapLevel:0 withBytes:&zero bytesPerRow:sizeof(zero)];
            texture.label = @"LoopUI transparent fallback";
            owner.TransparentTexture = texture;
            return texture;
        }

        id<MTLTexture> EnsureBackdropTexture(u32 requiredWidth, u32 requiredHeight)
        {
            LoopUIMetalOwner* owner = MetalOwner();
            const ResizeAction action = ShouldResize2D(g_rendererState->ShaderBackdropWidth, g_rendererState->ShaderBackdropHeight,
                requiredWidth, requiredHeight, owner.ShaderBackdropTexture != nil, g_rendererState->ShaderBackdropShrinkPending);
            g_rendererState->ShaderBackdropShrinkPending = false;
            if (action == ResizeAction::None) return owner.ShaderBackdropTexture;

            const u32 allocW = action == ResizeAction::Shrink ? requiredWidth : max(requiredWidth, g_rendererState->ShaderBackdropWidth);
            const u32 allocH = action == ResizeAction::Shrink ? requiredHeight : max(requiredHeight, g_rendererState->ShaderBackdropHeight);

            MTLTextureDescriptor* descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                                  width:allocW
                                                                                                 height:allocH
                                                                                              mipmapped:NO];
            descriptor.storageMode = MTLStorageModePrivate;
            descriptor.usage = MTLTextureUsageShaderRead;
            id<MTLTexture> texture = [owner.Device newTextureWithDescriptor:descriptor];
            if (!texture)
            {
                Log::Error("Metal renderer: could not allocate %ux%u custom shader backdrop texture", allocW, allocH);
                S_FAIL(S("Metal custom shader backdrop texture allocation failed"));
            }
            texture.label = @"LoopUI custom shader backdrop";
            owner.ShaderBackdropTexture = texture;
            g_rendererState->ShaderBackdropWidth = allocW;
            g_rendererState->ShaderBackdropHeight = allocH;
            return texture;
        }
    }

    ShaderBackendHandle Backend::CreateCustomShader(const ShaderDesc& desc, SArena* errorArena, ShaderError* outError, SString* outMessage)
    {
        if (outError) *outError = ShaderError::None;
        if (outMessage) *outMessage = {};

        @autoreleasepool
        {
            LoopUIMetalOwner* owner = MetalOwner();
            if (!owner || !owner.Device || !owner.Library)
            {
                if (outError) *outError = ShaderError::NotInitialized;
                return nullptr;
            }

            const u32 sourceLen = desc.Metal ? (desc.MetalLength > 0 ? desc.MetalLength : (u32)strlen(desc.Metal)) : 0;
            if (!desc.Metal || sourceLen == 0)
            {
                if (outError) *outError = ShaderError::MissingSource;
                return nullptr;
            }

            const u32 preambleLen = (u32)(sizeof(c_metalPreamble) - 1);
            const u32 epilogueLen = (u32)(sizeof(c_metalEpilogue) - 1);
            const size_t totalLen = (size_t)preambleLen + sourceLen + epilogueLen;

            SArenaScope scratch = SArena_Scratch(errorArena);
            char* wrapped = SArena_PushArrayNoZero<char>(scratch, totalLen + 1);
            memcpy(wrapped, c_metalPreamble, preambleLen);
            memcpy(wrapped + preambleLen, desc.Metal, sourceLen);
            memcpy(wrapped + preambleLen + sourceLen, c_metalEpilogue, epilogueLen);
            wrapped[totalLen] = '\0';

            NSString* source = [[NSString alloc] initWithBytes:wrapped length:totalLen encoding:NSUTF8StringEncoding];
            if (!source)
            {
                if (outError) *outError = ShaderError::InvalidArgument;
                return nullptr;
            }

            const char* labelText = (desc.Name && desc.Name[0] != '\0') ? desc.Name : "custom_shader.metal";
            MTLCompileOptions* options = [[MTLCompileOptions alloc] init];
            NSError* compileError = nil;
            id<MTLLibrary> library = [owner.Device newLibraryWithSource:source options:options error:&compileError];
            if (!library)
            {
                const char* detail = compileError ? compileError.localizedDescription.UTF8String : nullptr;
                Log::Error("Renderer: custom Metal shader '%s' failed to compile%s%s", labelText, detail ? ": " : "",
                    detail ? detail : "");
                if (outMessage && errorArena && detail) *outMessage = Utf8ToSString(errorArena, detail, (u32)strlen(detail));
                if (outError) *outError = ShaderError::CompileFailed;
                return nullptr;
            }

            id<MTLFunction> vertexFn = [owner.Library newFunctionWithName:@"loopui_quad_vertex"];
            id<MTLFunction> fragmentFn = [library newFunctionWithName:@"loopui_custom_fragment"];
            if (!vertexFn || !fragmentFn)
            {
                Log::Error("Renderer: custom Metal shader '%s' could not resolve pipeline functions", labelText);
                if (outError) *outError = ShaderError::PipelineFailed;
                return nullptr;
            }

            MTLRenderPipelineDescriptor* descriptor = [[MTLRenderPipelineDescriptor alloc] init];
            descriptor.label = [NSString stringWithUTF8String:labelText];
            descriptor.vertexFunction = vertexFn;
            descriptor.fragmentFunction = fragmentFn;
            descriptor.rasterSampleCount = 1;
            MTLRenderPipelineColorAttachmentDescriptor* color = descriptor.colorAttachments[0];
            color.pixelFormat = MTLPixelFormatBGRA8Unorm;
            color.blendingEnabled = YES;
            color.rgbBlendOperation = MTLBlendOperationAdd;
            color.alphaBlendOperation = MTLBlendOperationAdd;
            color.sourceRGBBlendFactor = MTLBlendFactorOne;
            color.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
            color.sourceAlphaBlendFactor = MTLBlendFactorOne;
            color.destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;

            NSError* pipelineError = nil;
            id<MTLRenderPipelineState> pipeline = [owner.Device newRenderPipelineStateWithDescriptor:descriptor error:&pipelineError];
            if (!pipeline)
            {
                const char* detail = pipelineError ? pipelineError.localizedDescription.UTF8String : nullptr;
                Log::Error("Renderer: custom Metal pipeline '%s' failed%s%s", labelText, detail ? ": " : "", detail ? detail : "");
                if (outMessage && errorArena && detail) *outMessage = Utf8ToSString(errorArena, detail, (u32)strlen(detail));
                if (outError) *outError = ShaderError::PipelineFailed;
                return nullptr;
            }

            return MetalRetainObject(pipeline);
        }
    }

    void Backend::DestroyCustomShader(ShaderBackendHandle* shader) { MetalReleaseObject(shader); }

    void Backend::OnCustomShaderDeviceLoss(ShaderBackendHandle) {}

    void CustomShaderReleaseResources()
    {
        if (!g_rendererState) return;
        LoopUIMetalOwner* owner = MetalOwner();
        owner.TransparentTexture = nil;
        owner.ShaderBackdropTexture = nil;
        g_rendererState->ShaderBackdropWidth = 0;
        g_rendererState->ShaderBackdropHeight = 0;
        g_rendererState->ShaderBackdropShrinkPending = false;
    }

    id<MTLTexture> MetalPrepareCustomShaderBackdrop(const CustomShaderPassData& pass)
    {
        LoopUIMetalOwner* owner = MetalOwner();
        id<MTLTexture> fallback = EnsureTransparentTexture();
        if (!pass.UsesBackdrop || pass.SrcW == 0 || pass.SrcH == 0 || !owner.CommandBuffer || !owner.Target) return fallback;

        id<MTLTexture> backdrop = EnsureBackdropTexture(pass.SrcW, pass.SrcH);
        if (!g_rendererState->RenderPassStarted)
        {
            MetalEnsureRenderEncoder(false);
        }
        MetalEndRenderEncoder();

        id<MTLBlitCommandEncoder> blit = [owner.CommandBuffer blitCommandEncoder];
        blit.label = @"LoopUI custom shader backdrop copy";
        [blit copyFromTexture:owner.Target
                  sourceSlice:0
                  sourceLevel:0
                 sourceOrigin:MTLOriginMake(pass.SrcX, pass.SrcY, 0)
                   sourceSize:MTLSizeMake(pass.SrcW, pass.SrcH, 1)
                    toTexture:backdrop
             destinationSlice:0
             destinationLevel:0
            destinationOrigin:MTLOriginMake(0, 0, 0)];
        [blit endEncoding];
        return backdrop;
    }

    id<MTLTexture> MetalCustomShaderTransparentTexture() { return EnsureTransparentTexture(); }
}
