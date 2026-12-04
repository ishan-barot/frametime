#version 450 core

layout(location = 0) in vec3 vNormal;
layout(location = 1) in vec3 vColour;

out vec4 fragColour;

// placeholder shading so the cubes read as solid objects instead of flat
// silhouettes. real lighting with a proper light source arrives in M3
const vec3 kFakeLightDir = normalize(vec3(0.4, 1.0, 0.6));

void main() {
    vec3  normal = normalize(vNormal);
    float lambert = max(dot(normal, kFakeLightDir), 0.0);

    // a little ambient so faces pointing away are not pure black
    vec3 shaded = vColour * (0.25 + 0.75 * lambert);

    fragColour = vec4(shaded, 1.0);
}