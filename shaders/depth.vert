#version 450 core

layout(location = 0) in vec3 vWorldPos;
layout(location = 1) in vec3 vNormal;
layout(location = 2) in vec3 vColour;
layout(location = 3) in vec4 vLightSpacePos;

out vec4 fragColour;

const int kMaxPointLights = 4;

struct PointLight {
    vec3  position;
    vec3  colour;
    float radius;
};

uniform vec3 uViewPos;

uniform vec3 uSunDirection;
uniform vec3 uSunColour;
uniform vec3 uAmbient;

uniform PointLight uPointLights[kMaxPointLights];
uniform int        uPointLightCount;

uniform float uShininess;
uniform float uSpecularStrength;

uniform sampler2D uShadowMap;
uniform float     uShadowBias;
uniform int       uShadowPCF;      // 0 off, 1 on
uniform int       uShadowDebug;    // 1 tints shadowed areas red

vec3 shade(vec3 normal, vec3 viewDir, vec3 lightDir, vec3 lightColour, vec3 albedo) {
    float diffuse = max(dot(normal, lightDir), 0.0);

    vec3  halfway  = normalize(lightDir + viewDir);
    float specular = pow(max(dot(normal, halfway), 0.0), uShininess);
    specular *= step(0.0001, diffuse) * uSpecularStrength;

    return lightColour * (albedo * diffuse + vec3(specular));
}

// returns 0 fully lit, 1 fully shadowed
float sunShadow(vec4 lightSpacePos, vec3 normal, vec3 lightDir) {
    // the perspective divide is a no-op for an orthographic light, but doing
    // it keeps this working if the light ever becomes a spot light
    vec3 projected = lightSpacePos.xyz / lightSpacePos.w;

    // clip space is -1..1, texture coordinates are 0..1
    projected = projected * 0.5 + 0.5;

    // past the far plane of the light's box, treat as lit
    if (projected.z > 1.0) return 0.0;

    // a surface nearly edge-on to the light needs a much bigger bias, because
    // one shadow map texel covers a long stretch of it. scaling by the angle
    // is what stops stripes on sloped surfaces without making contact shadows
    // float away from their object
    float cosTheta = clamp(dot(normal, lightDir), 0.0, 1.0);
    float bias = max(uShadowBias * (1.0 - cosTheta), uShadowBias * 0.15);

    if (uShadowPCF == 0) {
        float closest = texture(uShadowMap, projected.xy).r;
        return projected.z - bias > closest ? 1.0 : 0.0;
    }

    // percentage closer filtering: take nine samples in a 3x3 block around the
    // texel and average the results. one sample gives a hard jagged edge,
    // nine gives a soft one for nine times the lookup cost
    float shadow = 0.0;
    vec2  texel  = 1.0 / vec2(textureSize(uShadowMap, 0));

    for (int x = -1; x <= 1; ++x) {
        for (int y = -1; y <= 1; ++y) {
            float closest = texture(uShadowMap, projected.xy + vec2(x, y) * texel).r;
            shadow += projected.z - bias > closest ? 1.0 : 0.0;
        }
    }
    return shadow / 9.0;
}

void main() {
    vec3 normal   = normalize(vNormal);
    vec3 viewDir  = normalize(uViewPos - vWorldPos);
    vec3 albedo   = vColour;
    vec3 sunDir   = normalize(uSunDirection);

    vec3 colour = uAmbient * albedo;

    // only the sun casts shadows here. the point lights would each need their
    // own shadow map, which is where the cost starts to bite
    float shadow = sunShadow(vLightSpacePos, normal, sunDir);
    colour += shade(normal, viewDir, sunDir, uSunColour, albedo) * (1.0 - shadow);

    for (int i = 0; i < uPointLightCount; ++i) {
        vec3  toLight  = uPointLights[i].position - vWorldPos;
        float distance = length(toLight);

        float falloff = clamp(1.0 - distance / uPointLights[i].radius, 0.0, 1.0);
        falloff *= falloff;

        if (falloff > 0.0) {
            colour += shade(normal, viewDir, toLight / max(distance, 0.0001),
                            uPointLights[i].colour, albedo) * falloff;
        }
    }

    if (uShadowDebug == 1) {
        colour = mix(colour, vec3(1.0, 0.1, 0.1), shadow * 0.6);
    }

    fragColour = vec4(colour, 1.0);
}