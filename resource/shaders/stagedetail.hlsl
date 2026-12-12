// Shader model 5 numbers sampler2D textures in the order they are read, not by sampler register.
#ifdef SHADER_MODEL_5
#define SCREEN_TEXTURE(name, slot) Texture2D name##Texture : register(t##slot); SamplerState name##Sampler : register(s##slot)
#define READ(name, uv) name##Texture.Sample(name##Sampler, uv)
#else
#define SCREEN_TEXTURE(name, slot) sampler2D name : register(s##slot)
#define READ(name, uv) tex2D(name, uv)
#endif

SCREEN_TEXTURE(Upscaled, 0);
SCREEN_TEXTURE(Detailed, 1);
SCREEN_TEXTURE(Final, 2);
SCREEN_TEXTURE(Snapshot, 3);

float4 Settings : register(c0);

float4 main(float2 uv : TEXCOORD0) : COLOR0
{
	float3 upscaled = READ(Upscaled, uv).rgb;
	float3 stage = READ(Snapshot, uv).rgb;
	float3 relative = abs(READ(Final, uv).rgb - stage) / max(stage, Settings.y);
	float visible = 1.0 - saturate(max(relative.r, max(relative.g, relative.b)) * Settings.x);

	return float4(lerp(upscaled, READ(Detailed, uv).rgb, visible), 1.0);
}
