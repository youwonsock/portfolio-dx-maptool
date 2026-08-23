#include "MapToolLight.fx"
 
// instancing 적용 시 월드 행렬 변경 필요 (별도의 쉐이더 함수를 만들까?)

MeshOutput VS_Model(VertexModel input)
{
    MeshOutput output = (MeshOutput) 0;
	
    output.position = mul(input.position, input.world);
    //output.position = mul(input.position, World);
    
    output.worldPosition = output.position;
    output.position = mul(output.position, ViewProjection);
    
    output.uv = input.uv;
    
    float3 normal = mul(input.normal, (float3x3) input.world);
    float3 tangent = mul(input.tangent, (float3x3) input.world);
    float3x3 TBNMat = ComputeTBN(normal, tangent);
    
    float depth = output.position.z / output.position.w;
    output.color = float4(depth, depth, depth, 1); // depth value
    
    output.eye = normalize(GetCameraPosition() - output.worldPosition.xyz);
    output.eye = mul(output.eye, TBNMat);
    output.lightDir = mul(GlobalLight.direction, TBNMat);
    
    output.shadow = mul(output.worldPosition, ShadowViewProjection);
    
    return output;
}

// ------------------------------------------------------------------------------
//----------------------------------anim-----------------------------------------
// ------------------------------------------------------------------------------

struct KeyframeDesc
{
    int animIndex;
    uint currentFrame;
    uint nextFrame;
    float ratio;
    float sumTime;
    float speed;
    float2 padding;
};

cbuffer InstancedKeyframeBuffer
{
    KeyframeDesc Keyframes[MAX_MODEL_INSTANCE];
};

uint BoneIndex;
Texture2DArray TransformMap;

matrix LoadAnimationMatrix(int boneIndex, int currFrame, int animIndex)
{
    float4 c0, c1, c2, c3;

    matrix curr = 0;
    
    c0 = TransformMap.Load(int4(boneIndex * 4 + 0, currFrame, animIndex, 0));
    c1 = TransformMap.Load(int4(boneIndex * 4 + 1, currFrame, animIndex, 0));
    c2 = TransformMap.Load(int4(boneIndex * 4 + 2, currFrame, animIndex, 0));
    c3 = TransformMap.Load(int4(boneIndex * 4 + 3, currFrame, animIndex, 0));
    
    curr = matrix(c0, c1, c2, c3);

    return curr;
}

matrix InterpolateAnimationMatrix(int boneIndex, int currFrame, int nextFrame,
    int animIndex, float ratio)
{
    matrix current = LoadAnimationMatrix(boneIndex, currFrame, animIndex);
    matrix next = LoadAnimationMatrix(boneIndex, nextFrame, animIndex);
    return current + (next - current) * ratio;
}

matrix GetAnimationMatrix(VertexModel input)
{
    int animIndex = Keyframes[input.instanceID].animIndex;
    int currFrame = Keyframes[input.instanceID].currentFrame;
    int nextFrame = Keyframes[input.instanceID].nextFrame;
    float ratio = Keyframes[input.instanceID].ratio;
    float totalWeight = dot(input.blendWeights, 1.0f);
    if (totalWeight <= 0.0001f)
        return InterpolateAnimationMatrix(BoneIndex, currFrame, nextFrame, animIndex, ratio);

    matrix result = 0;
    result += InterpolateAnimationMatrix((int)input.blendIndices.x, currFrame, nextFrame, animIndex, ratio) * input.blendWeights.x;
    result += InterpolateAnimationMatrix((int)input.blendIndices.y, currFrame, nextFrame, animIndex, ratio) * input.blendWeights.y;
    result += InterpolateAnimationMatrix((int)input.blendIndices.z, currFrame, nextFrame, animIndex, ratio) * input.blendWeights.z;
    result += InterpolateAnimationMatrix((int)input.blendIndices.w, currFrame, nextFrame, animIndex, ratio) * input.blendWeights.w;
    return result / totalWeight;
}

MeshOutput VS_Animation(VertexModel input)
{
    MeshOutput output = (MeshOutput)0;
    
    matrix m = GetAnimationMatrix(input);
    output.position = mul(input.position, m);
    output.position = mul(output.position, input.world);
    output.worldPosition = output.position;
    output.position = mul(output.position, ViewProjection);
	output.color = float4(output.position.z / output.position.w,
		output.position.z / output.position.w, output.position.z / output.position.w, 1.0f);
    
    output.uv = input.uv;
    
    float3 normal = mul(mul(input.normal, (float3x3)m), (float3x3)input.world);
    float3 tangent = mul(mul(input.tangent, (float3x3)m), (float3x3)input.world);
    float3x3 TBNMat = ComputeTBN(normal, tangent);
    output.eye = mul(normalize(GetCameraPosition() - output.worldPosition.xyz), TBNMat);
    output.lightDir = mul(GlobalLight.direction, TBNMat);
    
    output.shadow = mul(output.worldPosition, ShadowViewProjection);
    
    //output.normal = mul(input.normal, (float3x3) input.world);
    //output.tangent = mul(input.tangent, (float3x3) input.world);
    
    return output;
}


//----------------------------------------------------------------
//-------------------------------PS-------------------------------
//----------------------------------------------------------------

float4 PS(MeshOutput input) : SV_TARGET
{
    float3 tangentSpaceNormal = float3(0.0f, 0.0f, 1.0f);
    if (EnableNormalMapping && HasNormalMap)
    {
        float2 normalXY = NormalMap.Sample(LinearSampler, input.uv).rg * 2.0f - 1.0f;
        tangentSpaceNormal = float3(normalXY,
            sqrt(saturate(1.0f - dot(normalXY, normalXY))));
    }
    float4 albedo = DiffuseMap.Sample(LinearSampler, input.uv);

    float4 color = albedo * ComputeLight(tangentSpaceNormal, input.uv, input.eye, input.lightDir) *
        GetShadowFactor(input.shadow);
    return EncodeSrgbOutput(color);
}

float4 PS_Depth(MeshOutput input) : SV_TARGET
{
    return input.color;
}

technique11 T0
{
    PASS_VP(P0, VS_Model, PS)
    PASS_VP(P1, VS_Animation, PS)

    PASS_VP(P2, VS_Model, PS_Depth)
    PASS_VP(P3, VS_Animation, PS_Depth)
};
