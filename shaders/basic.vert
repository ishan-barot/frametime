#version 450 core

layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec3 aColour;

layout(location = 0) out vec3 vNormal;
layout(location = 1) out vec3 vColour;

uniform mat4 uModel;
uniform mat4 uView;
uniform mat4 uProjection;

void main() {
    // the model matrix here is only translation and uniform scale, so we can
    // use it directly on the normal. the moment non-uniform scale shows up
    // this has to become the inverse transpose of the upper 3x3
    vNormal = mat3(uModel) * aNormal;
    vColour = aColour;

    gl_Position = uProjection * uView * uModel * vec4(aPosition, 1.0);
}