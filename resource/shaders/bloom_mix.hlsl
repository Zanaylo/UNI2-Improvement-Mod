// Shader model 5 numbers sampler2D textures in the order they are read, not by sampler register.
#ifdef SHADER_MODEL_5
#define SCREEN_TEXTURE(name, slot) Texture2D name##Texture : register(t##slot); SamplerState name##Sampler : register(s##slot)
#define READ(name, uv) name##Texture.Sample(name##Sampler, uv)
#else
#define SCREEN_TEXTURE(name, slot) sampler2D name : register(s##slot)
#define READ(name, uv) tex2D(name, uv)
#endif

SCREEN_TEXTURE(Frame, 0);
SCREEN_TEXTURE(Bloom, 1);

float4 Tuning : register(c0);

float4 main(float2 uv : TEXCOORD0) : COLOR0
{
	float3 scene = READ(Frame, uv).rgb;
	float3 glow = saturate(READ(Bloom, uv).rgb * Tuning.x);

	return float4(1.0f - (1.0f - scene) * (1.0f - glow), 1.0f);
}
