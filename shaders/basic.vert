#version 450 core

layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec3 aColour;

layout(location = 0) out vec3 vWorldPos;
layout(location = 1) out vec3 vNormal;
layout(location = 2) out vec3 vColour;
layout(location = 3) out vec4 vLightSpacePos;

uniform mat4 uModel;
uniform mat4 uView;
uniform mat4 uProjection;
uniform mat4 uLightSpace;

void main() {
    vec4 worldPos = uModel * vec4(aPosition, 1.0);

    vWorldPos = worldPos.xyz;
    vNormal   = mat3(uModel) * aNormal;
    vColour   = aColour;

    // same transform the depth pass used, so we can look this fragment up in
    // the shadow map later
    vLightSpacePos = uLightSpace * worldPos;

    gl_Position = uProjection * uView * worldPos;
}