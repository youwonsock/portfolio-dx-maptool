#include "MapToolLight.fx"

Texture2D MapAlphaTexture;

Texture2D Texture1; // color.r
Texture2D Texture2; // color.g
Texture2D Texture3; // color.b
Texture2D Texture4; // color.a

// use color to textures alpha value

PNCTOutput VS(PNCTVertex input)
{
    PNCTOutput output = (PNCTOutput)0;
    output.position = input.position;
	float4 worldPosition = mul(output.position, World);
    output.position = mul(output.position, ViewProjection);
	
    // need to make uv pos
    output.uv = input.uv;
	output.normal = input.normal;
    
    float depth = output.position.z / output.position.w;
    output.color = float4(depth, depth, depth, 1);  // depth value
    
    output.shadow = mul(worldPosition, ShadowViewProjection);
	
	return output;
}

float4 PS(PNCTOutput input) : SV_TARGET
{
    float4 result;
    float4 baseColor = DiffuseMap.Sample(LinearSampler, input.uv);
	float4 alpha = MapAlphaTexture.Sample(LinearSampler, input.uv);
    float4 texColor1 = Texture1.Sample(LinearSampler, input.uv);
    float4 texColor2 = Texture2.Sample(LinearSampler, input.uv);
    float4 texColor3 = Texture3.Sample(LinearSampler, input.uv);
    float4 texColor4 = Texture4.Sample(LinearSampler, input.uv);
	
	// Keep the visible layer priority identical to the Texture tab: 1 > 2 > 3 > 4.
	// Apply the lower-priority layers first so Texture1 wins when channels overlap.
	result = lerp(baseColor, texColor4, alpha.a);
	result = lerp(result, texColor3, alpha.b);
	result = lerp(result, texColor2, alpha.g);
	result = lerp(result, texColor1, alpha.r);
	
    float val = 0.28f + 0.72f * saturate(dot(normalize(input.normal), -normalize(GlobalLight.direction)));
    result = result * val * GlobalLight.diffuse;
    
    return result * GetShadowFactor(input.shadow);
}

float4 PS_RED(PNCTOutput input) : SV_TARGET
{
    return float4(1, 0, 0, 1);
}

float4 PS_Depth(PNCTOutput input) : SV_TARGET
{
    return input.color;
}

technique11 T0
{
	PASS_VP(P0, VS, PS)
	PASS_RS_VP(P1, FillModeWireFrame, VS, PS)

    PASS_VP(P2, VS, PS_Depth)
};
