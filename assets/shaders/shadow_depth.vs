#version 330

#define MAX_BONES 56

in vec3 vertexPosition;
in vec4 vertexBoneIndices;
in vec4 vertexBoneWeights;

uniform mat4 mvp;
uniform mat4 boneMatrices[MAX_BONES];
uniform int useSkinning;

void main()
{
    vec4 localPosition = vec4(vertexPosition, 1.0);
    float totalWeight = dot(vertexBoneWeights, vec4(1.0));
    if (useSkinning != 0 && totalWeight > 0.0001)
    {
        vec4 originalPosition = localPosition;
        localPosition =
            vertexBoneWeights.x * (boneMatrices[int(vertexBoneIndices.x)] * originalPosition) +
            vertexBoneWeights.y * (boneMatrices[int(vertexBoneIndices.y)] * originalPosition) +
            vertexBoneWeights.z * (boneMatrices[int(vertexBoneIndices.z)] * originalPosition) +
            vertexBoneWeights.w * (boneMatrices[int(vertexBoneIndices.w)] * originalPosition);
    }

    gl_Position = mvp * localPosition;
}
