#version 450 core

layout(location = 0) in vec3 vWorldPos;
layout(location = 1) in vec3 vNormal;
layout(location = 2) in vec3 vColour;

out vec4 fragColour;

const int kMaxPointLights = 4;

struct PointLight {
    vec3  position;
    vec3  colour;
    float radius;
};

uniform vec3 uViewPos;

uniform vec3 uSunDirection;  // points from the surface toward the sun
uniform vec3 uSunColour;
uniform vec3 uAmbient;

uniform PointLight uPointLights[kMaxPointLights];
uniform int        uPointLightCount;

uniform float uShininess;
uniform float uSpecularStrength;

// blinn-phong: instead of reflecting the light and comparing against the view
// direction, compare the normal against the halfway vector between light and
// view. cheaper, and the highlight holds its shape at grazing angles
vec3 shade(vec3 normal, vec3 viewDir, vec3 lightDir, vec3 lightColour, vec3 albedo) {
    float diffuse = max(dot(normal, lightDir), 0.0);

    vec3  halfway  = normalize(lightDir + viewDir);
    float specular = pow(max(dot(normal, halfway), 0.0), uShininess);

    // no specular on surfaces the light cannot reach, otherwise highlights
    // bleed around onto the dark side of an object
    specular *= step(0.0001, diffuse) * uSpecularStrength;

    return lightColour * (albedo * diffuse + vec3(specular));
}

void main() {
    vec3 normal  = normalize(vNormal);
    vec3 viewDir = normalize(uViewPos - vWorldPos);
    vec3 albedo  = vColour;

    vec3 colour = uAmbient * albedo;

    // the sun. a directional light has no position, so every surface in the
    // scene gets light arriving from the same direction
    colour += shade(normal, viewDir, normalize(uSunDirection), uSunColour, albedo);

    for (int i = 0; i < uPointLightCount; ++i) {
        vec3  toLight  = uPointLights[i].position - vWorldPos;
        float distance = length(toLight);

        // smooth falloff that actually reaches zero at the radius. real
        // inverse square never quite does, so lights end up being evaluated
        // across the whole scene for no visible gain
        float falloff = clamp(1.0 - distance / uPointLights[i].radius, 0.0, 1.0);
        falloff *= falloff;

        if (falloff > 0.0) {
            colour += shade(normal, viewDir, toLight / max(distance, 0.0001),
                            uPointLights[i].colour, albedo) * falloff;
        }
    }

    // GL_FRAMEBUFFER_SRGB is on, so the driver does the linear to srgb
    // conversion on write. everything above stays in linear space
    fragColour = vec4(colour, 1.0);
}