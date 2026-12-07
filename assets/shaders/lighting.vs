#version 330

#define MAX_BONES 56

in vec3 vertexPosition;
in vec2 vertexTexCoord;
in vec3 vertexNormal;
in vec4 vertexTangent;
in vec4 vertexColor;
in vec4 vertexBoneIndices;
in vec4 vertexBoneWeights;

out vec4 fragColor;
out vec2 fragTexCoord;
out vec3 fragNormal;
out vec3 fragTangent;
out float fragTangentSign;
out vec3 fragWorldPosition;
out vec4 fragPosLightSpace;

uniform mat4 mvp;
uniform mat4 matModel;
uniform mat4 lightViewProjection;
uniform mat4 boneMatrices[MAX_BONES];
uniform int useSkinning;
uniform vec3 inverseScaleSquared;

void main()
{
    fragColor = vec4(1.0);
    fragTexCoord = vertexTexCoord;

    vec4 localPosition = vec4(vertexPosition, 1.0);
    vec3 localNormal = vertexNormal;
    vec3 localTangent = vertexTangent.xyz;
    float totalWeight = dot(vertexBoneWeights, vec4(1.0));
    if (useSkinning != 0 && totalWeight > 0.0001)
    {
        vec4 originalPosition = localPosition;
        vec4 originalNormal = vec4(localNormal, 0.0);
        vec4 originalTangent = vec4(localTangent, 0.0);
        vec4 skinnedPosition =
            vertexBoneWeights.x * (boneMatrices[int(vertexBoneIndices.x)] * originalPosition) +
            vertexBoneWeights.y * (boneMatrices[int(vertexBoneIndices.y)] * originalPosition) +
            vertexBoneWeights.z * (boneMatrices[int(vertexBoneIndices.z)] * originalPosition) +
            vertexBoneWeights.w * (boneMatrices[int(vertexBoneIndices.w)] * originalPosition);
        vec4 skinnedNormal =
            vertexBoneWeights.x * (boneMatrices[int(vertexBoneIndices.x)] * originalNormal) +
            vertexBoneWeights.y * (boneMatrices[int(vertexBoneIndices.y)] * originalNormal) +
            vertexBoneWeights.z * (boneMatrices[int(vertexBoneIndices.z)] * originalNormal) +
            vertexBoneWeights.w * (boneMatrices[int(vertexBoneIndices.w)] * originalNormal);
        vec4 skinnedTangent =
            vertexBoneWeights.x * (boneMatrices[int(vertexBoneIndices.x)] * originalTangent) +
            vertexBoneWeights.y * (boneMatrices[int(vertexBoneIndices.y)] * originalTangent) +
            vertexBoneWeights.z * (boneMatrices[int(vertexBoneIndices.z)] * originalTangent) +
            vertexBoneWeights.w * (boneMatrices[int(vertexBoneIndices.w)] * originalTangent);
        localPosition = skinnedPosition;
        localNormal = skinnedNormal.xyz;
        localTangent = skinnedTangent.xyz;
    }

    vec4 worldPosition = matModel * localPosition;
    fragNormal = mat3(matModel) * (localNormal * inverseScaleSquared);
    fragTangent = mat3(matModel) * localTangent;
    fragTangentSign = vertexTangent.w;
    fragWorldPosition = worldPosition.xyz;
    fragPosLightSpace = lightViewProjection * worldPosition;

    gl_Position = mvp * localPosition;
}