#pragma pack_matrix(row_major)

cbuffer constants : register(b0)
{
    matrix VP;
};

cbuffer SpriteConstants : register(b1)
{
    float4 CameraRight;
    float4 CameraUp;
    float4 SubImageSize; // (가로 칸, 세로 칸, 1/가로, 1/세로)
};

// Sprite PNGs load as UNORM (sRGB-encoded). This pass writes into the linear HDR target and ToneMap
// encodes with pow(1 / DisplayGamma), so decode with the matching 2.2 curve (same as UberLit) exactly once here.
float4 DecodeSpriteTexel(float4 Texel)
{
    return float4(pow(max(Texel.rgb, 0.0f), 2.2f), Texel.a);
}

Texture2D SpriteTexture : register(t0);
SamplerState SpriteSampler : register(s0);

struct VS_INPUT
{
    float2 uv : POSITION; // 슬롯 0: 모서리
    float3 position : INSTANCE_POSITION; // 슬롯 1: 파티클
    float rotation : INSTANCE_ROTATION;
    float2 size : INSTANCE_SIZE;
    float subImageIndex : INSTANCE_SUBIMAGE;
    float4 color : INSTANCE_COLOR;
};

struct PS_INPUT
{
    float4 position : SV_POSITION;
    float2 uvA : TEXCOORD0;
    float2 uvB : TEXCOORD1;
    nointerpolation float2 cellMin : TEXCOORD3;
    float blend : TEXCOORD2;
    float4 color : COLOR0;
};

float2 CellUV(float index, float2 cornerUV)
{
    float2 cell = float2(fmod(index, SubImageSize.x), floor(index / SubImageSize.x));
    return (cell + cornerUV) * SubImageSize.zw;
}

PS_INPUT mainVS(VS_INPUT input)
{
    // 모서리 UV(0~1)를 중심 기준 오프셋(-0.5~0.5)으로. V는 아래로 증가하므로 뒤집는다
    float2 offset = float2(input.uv.x - 0.5f, 0.5f - input.uv.y) * input.size;

    float s, c;
    sincos(input.rotation, s, c);
    float3 right = CameraRight.xyz * c + CameraUp.xyz * s;
    float3 up = CameraUp.xyz * c - CameraRight.xyz * s;
    float3 world = input.position + right * offset.x + up * offset.y;

    float total = SubImageSize.x * SubImageSize.y;
    float indexA = floor(input.subImageIndex);
    float indexB = min(indexA + 1.0f, total - 1.0f);

    PS_INPUT output;
    output.position = mul(float4(world, 1.0f), VP);
    output.uvA = CellUV(indexA, input.uv);
    output.cellMin = CellUV(indexA, float2(0.0f, 0.0f));
    output.uvB = CellUV(indexB, input.uv);
    output.blend = frac(input.subImageIndex);
    output.color = input.color;
    return output;
}

float OutlineAlpha(float2 uv, float2 cellMin, float2 halfTexel)
{
    float2 cellMax = cellMin + SubImageSize.zw;
    if (any(uv < cellMin) || any(uv >= cellMax))
        return 0.0f;
    return SpriteTexture.SampleLevel(SpriteSampler, clamp(uv, cellMin + halfTexel, cellMax - halfTexel), 0).a;
}

float4 mainPS(PS_INPUT input) : SV_TARGET
{
    if (CameraRight.w > 0.5f)
    {
        // Sample inward from the silhouette, so no outline pixels extend beyond the hidden sprite.
        float2 dx = ddx(input.uvA) * 1.5f;
        float2 dy = ddy(input.uvA) * 1.5f;
        uint width, height;
        SpriteTexture.GetDimensions(width, height);
        float2 halfTexel = 0.5f / float2(width, height);
        clip(OutlineAlpha(input.uvA, input.cellMin, halfTexel) - 0.5f);
        float neighbor = min(
            min(OutlineAlpha(input.uvA - dx, input.cellMin, halfTexel), OutlineAlpha(input.uvA + dx, input.cellMin, halfTexel)),
            min(OutlineAlpha(input.uvA - dy, input.cellMin, halfTexel), OutlineAlpha(input.uvA + dy, input.cellMin, halfTexel)));
        clip(0.5f - neighbor - 0.001f);
        return float4(1.0f, 0.8f, 0.4f, 0.9f * input.color.a);
    }

    float4 texel = DecodeSpriteTexel(SpriteTexture.Sample(SpriteSampler, input.uvA));
    if (input.blend > 0.0f)
    {
        texel = lerp(texel, DecodeSpriteTexel(SpriteTexture.Sample(SpriteSampler, input.uvB)), input.blend);
    }
    return texel * input.color;
}
