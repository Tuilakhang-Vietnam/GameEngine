#version 330

in vec3 localPosition;

out vec4 finalColor;

uniform sampler2D texture0;
uniform vec4 colDiffuse;

void main()
{
    vec3 direction = normalize(localPosition);
    vec2 uv = vec2(
        atan(direction.z, direction.x) * 0.15915494309 + 0.5,
        0.5 - asin(clamp(direction.y, -1.0, 1.0)) * 0.31830988618
    );

    finalColor = texture(texture0, uv) * colDiffuse;
}
