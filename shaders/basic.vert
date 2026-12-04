#version 450 core

layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec3 aColour;

// a mat4 attribute eats four consecutive locations, so 3 4 5 6 are all taken
// by this one. the next free location is 7
layout(location = 3) in mat4 aModel;

layout(location = 0) out vec3 vWorldPos;
layout(location = 1) out vec3 vNormal;
layout(location = 2) out vec3 vColour;
layout(location = 3) out vec4 vLightSpacePos;

uniform mat4 uView;
uniform mat4 uProjection;
uniform mat4 uLightSpace;

void main() {
    // the model matrix now arrives as vertex data with a divisor of 1, so the
    // gpu fetches a new one per instance instead of the cpu uploading one per
    // draw call. that upload was the bottleneck
    vec4 worldPos = aModel * vec4(aPosition, 1.0);

    vWorldPos      = worldPos.xyz;
    vNormal        = mat3(aModel) * aNormal;
    vColour        = aColour;
    vLightSpacePos = uLightSpace * worldPos;

    gl_Position = uProjection * uView * worldPos;
}