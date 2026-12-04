#version 450 core

layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aColour;

layout(location = 0) out vec3 vColour;

uniform float uTime;

void main() {
    // nudge the quad so you can see the hot reload doing something when you
    // change this line and save. delete it once it stops being fun
    float wobble = sin(uTime * 2.0) * 0.05;

    vColour     = aColour;
    gl_Position = vec4(aPosition.x + wobble, aPosition.yz, 1.0);
}