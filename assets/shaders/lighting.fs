#version 330

in vec4 fragColor;
in vec2 fragTexCoord;
in vec3 fragNormal;
in vec3 fragTangent;
in float fragTangentSign;
in vec3 fragWorldPosition;
in vec4 fragPosLightSpace;

out vec4 finalColor;

uniform vec4 colDiffuse;
uniform sampler2D texture0;
uniform sampler2D texture2;
uniform int useNormalMap;
uniform int receiveShadows;
uniform vec3 lightDirection;
uniform vec4 ambient;
uniform vec3 cameraPosition;
uniform vec3 materialAmbient;
uniform vec3 materialDiffuse;
uniform vec3 materialSpecular;
uniform float materialShininess;
uniform sampler2D environmentMap;
uniform float environmentStrength;
uniform sampler2D shadowMap;

float CalculateShadow(vec4 lightSpacePosition, vec3 normal, vec3 light)
{
    vec3 projected = lightSpacePosition.xyz / lightSpacePosition.w;
    projected = projected * 0.5 + 0.5;

    if (projected.z < 0.0 || projected.z > 1.0 ||
        projected.x < 0.0 || projected.x > 1.0 ||
        projected.y < 0.0 || projected.y > 1.0)
    {
        return 0.0;
    }

    float ndl = max(dot(normal, light), 0.0);
    float bias = max(0.004 * (1.0 - ndl), 0.001);
    vec2 texelSize = 1.0 / vec2(textureSize(shadowMap, 0));
    float shadow = 0.0;

    for (int i = 0; i < 4; ++i)
    {
        vec2 offset = vec2(float(i & 1) - 0.5, float(i >> 1) - 0.5) * texelSize;
        float closestDepth = texture(shadowMap, projected.xy + offset).r;
        shadow += projected.z - bias > closestDepth ? 1.0 : 0.0;
    }

    return shadow * 0.25;
}

void main()
{
    vec3 N = normalize(fragNormal);
    if (useNormalMap != 0)
    {
        vec3 tangent = fragTangent - N * dot(N, fragTangent);
        vec3 bitangent;
        if (dot(tangent, tangent) > 0.000001)
        {
            tangent = normalize(tangent);
            bitangent = normalize(cross(N, tangent)) * fragTangentSign;
        }
        else
        {
            vec3 positionDx = dFdx(fragWorldPosition);
            vec3 positionDy = dFdy(fragWorldPosition);
            vec2 texCoordDx = dFdx(fragTexCoord);
            vec2 texCoordDy = dFdy(fragTexCoord);
            float determinant = texCoordDx.x * texCoordDy.y -
                texCoordDx.y * texCoordDy.x;
            if (abs(determinant) > 0.000001)
            {
                tangent = normalize(
                    (positionDx * texCoordDy.y - positionDy * texCoordDx.y) /
                    determinant
                );
                bitangent = normalize(
                    (positionDy * texCoordDx.x - positionDx * texCoordDy.x) /
                    determinant
                );
            }
            else
            {
                vec3 reference = abs(N.y) < 0.999
                    ? vec3(0.0, 1.0, 0.0)
                    : vec3(1.0, 0.0, 0.0);
                tangent = normalize(cross(reference, N));
                bitangent = normalize(cross(N, tangent));
            }
        }

        vec3 tangentNormal = texture(texture2, fragTexCoord).xyz * 2.0 - 1.0;
        N = normalize(mat3(tangent, bitangent, N) * tangentNormal);
    }

    vec3 L = normalize(lightDirection);
    vec3 V = normalize(cameraPosition - fragWorldPosition);
    float ndl = max(dot(N, L), 0.0);
    float shadow = (receiveShadows != 0 && ndl > 0.0)
        ? CalculateShadow(fragPosLightSpace, N, L)
        : 0.0;

    vec3 H = normalize(L + V);
    float specularStrength = ndl > 0.0
        ? pow(max(dot(N, H), 0.0), max(materialShininess, 1.0) * 4.0) * 2.0
        : 0.0;

    vec4 texelColor = texture(texture0, fragTexCoord);
    vec3 albedo = pow(texelColor.rgb, vec3(2.2)) *
        fragColor.rgb * colDiffuse.rgb;
    vec3 hemisphereAmbient = mix(
        ambient.rgb * 0.5,
        ambient.rgb,
        N.y * 0.5 + 0.5
    ) * materialAmbient;
    vec3 diffuseLighting = (1.0 - shadow) * materialDiffuse * ndl;
    vec3 specularLighting = (1.0 - shadow) *
        (vec3(1.0) * materialSpecular * specularStrength);
    vec3 environmentReflection = vec3(0.0);

    if (environmentStrength > 0.0)
    {
        vec3 reflectionDirection = reflect(-V, N);
        vec2 environmentUV = vec2(
            atan(reflectionDirection.z, reflectionDirection.x) * 0.15915494309 + 0.5,
            0.5 - asin(clamp(reflectionDirection.y, -1.0, 1.0)) * 0.31830988618
        );
        float fresnel = 0.2 + 0.8 *
            pow(1.0 - max(dot(N, V), 0.0), 5.0);
        environmentReflection = textureLod(environmentMap, environmentUV, 6.0).rgb *
            fresnel * materialSpecular * environmentStrength;
    }

    vec3 linearColor = albedo * (hemisphereAmbient + diffuseLighting) +
        specularLighting + environmentReflection;
    vec3 surfaceColor = pow(clamp(linearColor, 0.0, 1.0), vec3(1.0 / 2.2));

    finalColor = vec4(
        surfaceColor,
        texelColor.a * fragColor.a * colDiffuse.a
    );
}