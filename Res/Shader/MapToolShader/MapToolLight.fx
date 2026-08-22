#ifndef _MAP_TOOL_GLOBAL_LIGHT_FX_
#define _MAP_TOOL_GLOBAL_LIGHT_FX_\

#include "MapToolGlobalShader.fx"

Texture2D DiffuseMap;
Texture2D SpecularMap;
Texture2D NormalMap;
Texture2D ShadowMap;

// Interactive editor diagnostics can switch these paths without changing the
// loaded material or render pipeline. They default to the production behavior.
bool EnableNormalMapping = true;
bool EnableDepthShadow = true;
bool HasNormalMap = false;

/// Struct ///

struct LightDesc
{
    float4 ambient;
    float4 diffuse;
    float4 specular;
    float4 emissive;
    float3 direction;
    float Padding;
};

struct MatrealDesc
{
    float4 ambient;
    float4 diffuse;
    float4 specular;
    float4 emissive;
};

/// Struct ///


/// constant buffer ///

cbuffer LightBuffer
{
    LightDesc GlobalLight;
};

cbuffer MaterialBuffer
{
    MatrealDesc Matreal;
};

/// constant buffer ///



/// Function ///

float ComputeFresnel_Map(float3 reflect, float3 normal, float F0)
{
    float cosAngle = 1 - saturate(dot(reflect, normal));
    float result = pow(cosAngle, 5.0f);
    result = saturate(mad(result, 1 - saturate(F0), F0));
    return result;
}

float ComputeFresnel_Light(float3 light, float3 normal, float F0)
{
    float cosAngle = 1 - saturate(dot(light, normal));
    float result = cosAngle * cosAngle;
    result = result * result;
    result = result * cosAngle;
    result = saturate(mad(result, 1 - saturate(F0), F0));
    return result;
}

float3 Refraction(float3 normal, float3 incident, float eta)
{
    float cosl = dot(normal, incident);
    float cosT2 = 1.0f - eta * eta * (1.0f - cosl * cosl);
    
    return eta * incident - (eta * cosl + sqrt(abs(cosT2))) * normal;
}

float3 GetHalfVector(float3 lightDirection, float3 viewDirection)
{
    return normalize(lightDirection + viewDirection);
}

float4 ComputeLight(float3 normal, float2 uv, float3 eye, float3 lightDirection)
{
    float4 ambientColor = 0;
    float4 diffuseColor = 0;
    float4 specularColor = 0;
    float4 emissiveColor = 0;
    
    // ambient
    {
        ambientColor = GlobalLight.ambient * max(Matreal.ambient, float4(0.28f, 0.28f, 0.28f, 1.0f));
    }
    
    //diffuse
    {
        float val = saturate(dot(normalize(normal), -normalize(lightDirection)));
        diffuseColor = val * Matreal.diffuse * GlobalLight.diffuse;
    }
    
    //specular
    {
        float3 R = reflect(lightDirection, normal);
        R = normalize(R);
        
        float val = saturate(dot(eye, R));
        float specular = pow(val, 10);

        float specularMask = SpecularMap.Sample(LinearSampler, uv).r;
        specularColor = GlobalLight.specular * Matreal.specular * specular * specularMask;
    }
    
    //emissive
    {
        float val = saturate(dot(eye, normal));
        float emissive = 1.0f - val;
        
        emissive = smoothstep(0.0f, 1.0f, emissive);
        emissive = pow(emissive, 2.0f);

        emissiveColor = GlobalLight.emissive * Matreal.emissive * emissive;
    }
    
    float4 color = ambientColor + diffuseColor + specularColor + emissiveColor;
    return float4(max(color.xyz, 0.08f), 1.0f);
}

// The swap chain intentionally stays UNORM so the existing editor/UI path is
// unchanged. New BC7 sRGB assets are sampled in linear space, so encode their
// lit result before writing it to that target.
float4 EncodeSrgbOutput(float4 linearColor)
{
    linearColor.rgb = pow(saturate(linearColor.rgb), 1.0f / 2.2f);
    return linearColor;
}

float4 GetShadowFactor(float4 shadow)
{
	if (!EnableDepthShadow)
		return 1.0f;
    float2 vShadowProj = 0.0f;
    if (shadow.w <= 0.0f)
        return 1.0f;
    vShadowProj = shadow.xy / shadow.w;
    if (any(vShadowProj < 0.0f) || any(vShadowProj > 1.0f))
        return 1.0f;
    float shadowMap = ShadowMap.Sample(ClampSampler, vShadowProj);
    
    float depth = shadow.z / shadow.w;
    
    if (shadowMap + 0.006f <= depth)
        return float4(0.5f, 0.5f, 0.5f, 1.0f);
    return 1.0f;
}

float3x3 ComputeTBN(float3 normal, float3 tangent)
{
    float3 Normal = normalize(normal); 
    float3 Tangent = normalize(tangent);
    float3 Binormal = normalize(cross(Normal, Tangent)); 
    float3x3 TBN = float3x3(Tangent, Binormal, Normal); 
    
    return transpose(TBN);
}

/// Function ///

#endif
