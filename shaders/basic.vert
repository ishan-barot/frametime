#version 450 core

layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec3 aColour;

// the fragment shader needs the surface position in world space to work out
// the direction to each light and to the eye, so we hand it over here
layout(location = 0) out vec3 vWorldPos;
layout(location = 1) out vec3 vNormal;
layout(location = 2) out vec3 vColour;

uniform mat4 uModel;
uniform mat4 uView;
uniform mat4 uProjection;

void main() {
    vec4 worldPos = uModel * vec4(aPosition, 1.0);

    vWorldPos = worldPos.xyz;

    // only translation and uniform scale in uModel right now, so the plain
    // upper 3x3 is fine. non-uniform scale would need the inverse transpose
    vNormal = mat3(uModel) * aNormal;
    vColour = aColour;

    gl_Position = uProjection * uView * worldPos;
}