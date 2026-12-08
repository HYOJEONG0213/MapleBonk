#pragma pack_matrix(row_major)

#include "ColorSpace.hlsli"

cbuffer constants : register(b0)
{
    matrix VP;
};

cbuffer Worldconstants : register(b2)
{
    matrix World;
};

// UBillboardComponent가 제출하는 FBillboardConstants와 동일한 레이아웃이다.
cbuffer MaterialParams : register(b1)
{
    float CurrentFrame;
    float AtlasRowSize;
    float AtlasColSize;
    float SpriteAlpha;
    float4 Tint;
    float DecodeSRGB;
    uint UseInstances;
    float AtmosphereAmount;
    float FlashAmount;
    // Atlas cell as (u offset, v offset, u size, v size). A negative u size mirrors the sprite.
    float4 UVRect;
};

struct BillboardInstance
{
    row_major float4x4 World;
    float4 TintAndAlpha;
    float4 UVRect;
    float4 Occlusion;
};

StructuredBuffer<BillboardInstance> Instances : register(t1);

struct VS_INPUT
{
    float3 position : POSITION;
    float2 uv : TEXCOORD0;
};

struct PS_INPUT
{
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
    nointerpolation float4 tintAndAlpha : TEXCOORD1;
    nointerpolation float fade : TEXCOORD2;
    nointerpolation float atmosphere : TEXCOORD3;
    nointerpolation float flash : TEXCOORD4;
};

Texture2D SpriteTexture : register(t0);
SamplerState SpriteSampler : register(s0);

PS_INPUT mainVS(VS_INPUT input, uint instanceId : SV_InstanceID)
{
    PS_INPUT output;
    float4 WorldPosition;
    float4 uvRect;
    if (UseInstances != 0)
    {
        BillboardInstance instance = Instances[instanceId];
        WorldPosition = mul(float4(input.position, 1.0f), instance.World);
        output.tintAndAlpha = instance.TintAndAlpha;
        uvRect = instance.UVRect;
        output.fade = instance.Occlusion.x;
        output.atmosphere = instance.Occlusion.y;
        output.flash = instance.Occlusion.z;
    }
    else
    {
        WorldPosition = mul(float4(input.position, 1.0f), World);
        output.tintAndAlpha = float4(Tint.rgb, SpriteAlpha);
        uvRect = UVRect;
        output.fade = 0.0f;
        output.atmosphere = AtmosphereAmount;
        output.flash = FlashAmount;
    }
    output.position = mul(WorldPosition, VP);
    output.uv = uvRect.xy + input.uv * uvRect.zw;
    return output;
}

float4 mainPS(PS_INPUT input) : SV_TARGET
{
    float4 color = SpriteTexture.Sample(SpriteSampler, input.uv);
    color *= input.tintAndAlpha;
    // 투명한 배경은 색과 깊이를 모두 버리고, 아이콘 본체는 불투명하게 그린다.
    clip(color.a - 0.5f);
    if (input.fade > 0.0f)
    {
        static const uint Thresholds[16] = {
            0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5
        };
        uint2 cell = uint2(input.position.xy) & 3u;
        float threshold = (Thresholds[cell.y * 4u + cell.x] + 0.5f) / 16.0f;
        clip(threshold - input.fade);
    }
    if (input.atmosphere > 0.0f)
    {
        const float atmosphere = saturate(input.atmosphere);
        const float gray = dot(color.rgb, float3(0.2126f, 0.7152f, 0.0722f));
        const float3 hazeColor = float3(0.73f, 0.78f, 0.83f);
        const float3 desaturated = lerp(color.rgb, gray.xxx, atmosphere);
        color.rgb = lerp(desaturated, hazeColor, atmosphere * 0.55f);
    }
    if (input.flash > 0.0f)
        color.rgb = lerp(color.rgb, float3(1.0f, 1.0f, 1.0f), saturate(input.flash));
    if (DecodeSRGB > 0.5f)
        color.rgb = SRGBToLinear(color.rgb);
    return float4(color.rgb, 1.0f);
}
