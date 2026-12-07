#version 330

in vec3 vertexPosition;

out vec3 localPosition;

uniform mat4 mvp;

void main()
{
    localPosition = vertexPosition;

    vec4 clipPosition = mvp * vec4(vertexPosition, 1.0);
    gl_Position = clipPosition.xyww;
}
