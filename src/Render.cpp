#include "Render.h"

#include "raylib.h"

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#endif
#include "raymath.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
#include "rlgl.h"

#include <algorithm>
#include <cstdio>
#include <cmath>
#include <string>
#include <utility>

namespace
{
constexpr int shadowMapSize = 1024;
constexpr unsigned shadowUpdateInterval = 2;
constexpr int maxLodLevels = 2;
constexpr float lodDistances[] = {12.0f, 24.0f};
constexpr int shadowSlot = 10;
constexpr int environmentSlot = 9;
constexpr Vector3 sunDirection = {0.408248f, 0.816497f, 0.408248f};

bool RequiredAssetsExist()
{
    return FileExists("assets/shaders/lighting.vs") &&
        FileExists("assets/shaders/lighting.fs") &&
        FileExists("assets/shaders/shadow_depth.vs") &&
        FileExists("assets/shaders/shadow_depth.fs") &&
        FileExists("assets/shaders/skybox.vs") &&
        FileExists("assets/shaders/skybox.fs") &&
        FileExists("assets/skys/puffy/blue-02.png");
}

void SetModelShader(Model &model, ge::Shader &shader)
{
    for (int materialIndex = 0; materialIndex < model.materialCount; ++materialIndex)
    {
        model.materials[materialIndex].shader = shader.GetRaylibShader();
    }
}

void SetBoneMatrices(
    ge::Shader &shader,
    const std::array<int, ge::maxSkinningBones> &locations,
    const Model &model
)
{
    if (model.skeleton.boneCount <= 0 ||
        model.skeleton.boneCount > ge::maxSkinningBones ||
        model.boneMatrices == nullptr)
    {
        return;
    }

    for (int boneIndex = 0; boneIndex < model.skeleton.boneCount; ++boneIndex)
    {
        if (locations[boneIndex] >= 0)
        {
            SetShaderValueMatrix(
                shader.GetRaylibShader(),
                locations[boneIndex],
                model.boneMatrices[boneIndex]
            );
        }
    }
}

bool HasNormalMap(const Model &model)
{
    for (int materialIndex = 0; materialIndex < model.materialCount; ++materialIndex)
    {
        const unsigned int textureId =
            model.materials[materialIndex].maps[MATERIAL_MAP_NORMAL].texture.id;
        if (textureId != 0 && textureId != rlGetTextureIdDefault())
        {
            return true;
        }
    }
    return false;
}

const Model *GetPartModel(
    const ge::SceneNode &node,
    const Model &partModel,
    const std::unordered_map<std::string, Model> &meshModels
)
{
    if (node.meshPath.empty())
    {
        return &partModel;
    }

    const auto model = meshModels.find(node.meshPath);
    return model == meshModels.end() ? nullptr : &model->second;
}

std::string LodPath(const std::string &path, int level)
{
    const std::size_t dot = path.find_last_of('.');
    const std::string suffix = "_lod" + std::to_string(level);
    if (dot == std::string::npos)
    {
        return path + suffix;
    }
    return path.substr(0, dot) + suffix + path.substr(dot);
}

ge::Frustum ExtractFrustum(const Matrix &m)
{
    ge::Frustum frustum;
    frustum.planes[0] = {m.m3 + m.m0, m.m7 + m.m4, m.m11 + m.m8, m.m15 + m.m12};
    frustum.planes[1] = {m.m3 - m.m0, m.m7 - m.m4, m.m11 - m.m8, m.m15 - m.m12};
    frustum.planes[2] = {m.m3 + m.m1, m.m7 + m.m5, m.m11 + m.m9, m.m15 + m.m13};
    frustum.planes[3] = {m.m3 - m.m1, m.m7 - m.m5, m.m11 - m.m9, m.m15 - m.m13};
    frustum.planes[4] = {m.m3 + m.m2, m.m7 + m.m6, m.m11 + m.m10, m.m15 + m.m14};
    frustum.planes[5] = {m.m3 - m.m2, m.m7 - m.m6, m.m11 - m.m10, m.m15 - m.m14};
    return frustum;
}

bool BoxInFrustum(const ge::Frustum &frustum, const Vector3 &low, const Vector3 &high)
{
    for (const Vector4 &plane : frustum.planes)
    {
        const float x = plane.x >= 0.0f ? high.x : low.x;
        const float y = plane.y >= 0.0f ? high.y : low.y;
        const float z = plane.z >= 0.0f ? high.z : low.z;
        if (plane.x * x + plane.y * y + plane.z * z + plane.w < 0.0f)
        {
            return false;
        }
    }
    return true;
}

void WorldBox(
    const ge::SceneNode &node,
    const BoundingBox &local,
    Vector3 &low,
    Vector3 &high
)
{
    const float ax = node.position.x + local.min.x * node.size.x;
    const float bx = node.position.x + local.max.x * node.size.x;
    const float ay = node.position.y + local.min.y * node.size.y;
    const float by = node.position.y + local.max.y * node.size.y;
    const float az = node.position.z + local.min.z * node.size.z;
    const float bz = node.position.z + local.max.z * node.size.z;
    low = {std::fmin(ax, bx), std::fmin(ay, by), std::fmin(az, bz)};
    high = {std::fmax(ax, bx), std::fmax(ay, by), std::fmax(az, bz)};
}

void UpdateLightCamera(Camera3D &light, const Vector3 &focus)
{
    const float texel = light.fovy / static_cast<float>(shadowMapSize);
    const Vector3 forward = Vector3Negate(sunDirection);
    const Vector3 right = Vector3Normalize(
        Vector3CrossProduct(forward, {0.0f, 1.0f, 0.0f})
    );
    const Vector3 up = Vector3CrossProduct(right, forward);
    const float x = std::floor(Vector3DotProduct(focus, right) / texel) * texel;
    const float y = std::floor(Vector3DotProduct(focus, up) / texel) * texel;
    const float z = Vector3DotProduct(focus, forward);
    const Vector3 snapped = Vector3Add(
        Vector3Add(Vector3Scale(right, x), Vector3Scale(up, y)),
        Vector3Scale(forward, z)
    );
    light.target = snapped;
    light.position = Vector3Add(snapped, Vector3Scale(sunDirection, 20.0f));
}

void DrawSunLensFlare(const Camera3D &camera)
{
    const Vector3 viewDirection = Vector3Normalize(
        Vector3Subtract(camera.target, camera.position)
    );
    const float alignment = Vector3DotProduct(viewDirection, sunDirection);
    if (alignment <= 0.92f)
    {
        return;
    }

    const Vector3 sunPoint = Vector3Add(
        camera.position,
        Vector3Scale(sunDirection, 30.0f)
    );
    const Vector2 sunScreenPosition = GetWorldToScreen(sunPoint, camera);
    const float screenWidth = static_cast<float>(GetScreenWidth());
    const float screenHeight = static_cast<float>(GetScreenHeight());
    if (sunScreenPosition.x < 0.0f || sunScreenPosition.x >= screenWidth ||
        sunScreenPosition.y < 0.0f || sunScreenPosition.y >= screenHeight)
    {
        return;
    }

    const float fade = (alignment - 0.92f) / 0.08f;
    const float intensity = fade * fade * (3.0f - 2.0f * fade);
    const Vector2 screenCenter = {screenWidth * 0.5f, screenHeight * 0.5f};
    const Color transparent = {255, 220, 160, 0};

    BeginBlendMode(BLEND_ADDITIVE);
    DrawCircleGradient(
        sunScreenPosition,
        112.0f,
        {255, 165, 75, static_cast<unsigned char>(42.0f * intensity)},
        transparent
    );
    DrawCircleGradient(
        sunScreenPosition,
        46.0f,
        {255, 220, 145, static_cast<unsigned char>(78.0f * intensity)},
        transparent
    );

    constexpr float pi = 3.14159265358979323846f;
    for (int ray = 0; ray < 12; ++ray)
    {
        const float angle = pi * static_cast<float>(ray) / 6.0f;
        const float rayLength = ray % 3 == 0 ? 100.0f : (ray % 2 == 0 ? 58.0f : 34.0f);
        const Vector2 rayStart = {
            sunScreenPosition.x + std::cos(angle) * 13.0f,
            sunScreenPosition.y + std::sin(angle) * 13.0f
        };
        const Vector2 rayEnd = {
            sunScreenPosition.x + std::cos(angle) * rayLength,
            sunScreenPosition.y + std::sin(angle) * rayLength
        };
        DrawLineEx(
            rayStart,
            rayEnd,
            2.5f,
            {255, 185, 100, static_cast<unsigned char>(12.0f * intensity)}
        );
        DrawLineEx(
            rayStart,
            rayEnd,
            0.9f,
            {255, 245, 215, static_cast<unsigned char>(48.0f * intensity)}
        );
    }

    DrawLineEx(
        {sunScreenPosition.x - 125.0f, sunScreenPosition.y},
        {sunScreenPosition.x + 125.0f, sunScreenPosition.y},
        3.0f,
        {255, 185, 105, static_cast<unsigned char>(12.0f * intensity)}
    );
    DrawLineEx(
        {sunScreenPosition.x - 95.0f, sunScreenPosition.y},
        {sunScreenPosition.x + 95.0f, sunScreenPosition.y},
        1.0f,
        {255, 240, 205, static_cast<unsigned char>(38.0f * intensity)}
    );

    const Vector2 ghostPosition = {
        sunScreenPosition.x + (screenCenter.x - sunScreenPosition.x) * 1.35f,
        sunScreenPosition.y + (screenCenter.y - sunScreenPosition.y) * 1.35f
    };
    DrawCircleGradient(
        ghostPosition,
        34.0f,
        {135, 195, 255, static_cast<unsigned char>(50.0f * intensity)},
        transparent
    );
    const Vector2 secondaryGhostPosition = {
        sunScreenPosition.x + (screenCenter.x - sunScreenPosition.x) * 0.65f,
        sunScreenPosition.y + (screenCenter.y - sunScreenPosition.y) * 0.65f
    };
    DrawCircleGradient(
        secondaryGhostPosition,
        17.0f,
        {205, 145, 255, static_cast<unsigned char>(38.0f * intensity)},
        transparent
    );
    DrawCircleGradient(
        sunScreenPosition,
        12.0f,
        {255, 255, 235, static_cast<unsigned char>(220.0f * intensity)},
        transparent
    );
    EndBlendMode();
}
}

Render::Render()
{
}

Render::~Render()
{
    Shutdown();
}

bool Render::Initialize(const ge::Arguments &arguments)
{
    if (!RequiredAssetsExist() &&
        !ChangeDirectory(TextFormat("%s../", GetApplicationDirectory())))
    {
        TraceLog(LOG_ERROR, "Could not locate project assets from the application directory");
        return false;
    }

    if (!RequiredAssetsExist())
    {
        TraceLog(LOG_ERROR, "Required shader or skybox assets are missing");
        return false;
    }

    SetConfigFlags(FLAG_VSYNC_HINT);
    InitWindow(
        arguments.ScreenWidth(),
        arguments.ScreenHeight(),
        "GameEngine"
    );
    if (!IsWindowReady())
    {
        TraceLog(LOG_ERROR, "Failed to initialize the game window");
        return false;
    }

    windowReady_ = true;
    rlSetClipPlanes(0.1, 40.0);
    SetTargetFPS(arguments.TargetFps());

    if (!InitializeResources())
    {
        Shutdown();
        return false;
    }

    return true;
}

bool Render::LoadSceneModels(const ge::Scene &scene)
{
    const ge::SceneNode *workspace = scene.Workspace();
    if (workspace == nullptr)
    {
        TraceLog(LOG_ERROR, "Cannot load scene models without a workspace");
        return false;
    }

    for (const ge::SceneNode &node : workspace->children)
    {
        if (node.type != ge::SceneNodeType::Part ||
            node.meshPath.empty() ||
            meshModels_.find(node.meshPath) != meshModels_.end())
        {
            continue;
        }

        Model model = LoadModel(node.meshPath.c_str());
        if (model.meshCount == 0 || model.materialCount == 0)
        {
            if (model.meshCount > 0)
            {
                UnloadModel(model);
            }
            TraceLog(
                LOG_ERROR,
                "Failed to load mesh '%s' for part '%s'",
                node.meshPath.c_str(),
                node.name.c_str()
            );
            return false;
        }

        SetModelShader(model, lightingShader_);
        meshModels_.emplace(node.meshPath, model);
        std::vector<Model> lods;
        for (int level = 1; level <= maxLodLevels; ++level)
        {
            const std::string lodPath = LodPath(node.meshPath, level);
            if (!FileExists(lodPath.c_str()))
            {
                break;
            }
            Model lod = LoadModel(lodPath.c_str());
            if (lod.meshCount == 0 || lod.materialCount == 0)
            {
                if (lod.meshCount > 0)
                {
                    UnloadModel(lod);
                }
                break;
            }
            SetModelShader(lod, lightingShader_);
            lods.push_back(lod);
        }
        if (!lods.empty())
        {
            meshLods_.emplace(node.meshPath, std::move(lods));
        }
    }

    return true;
}

const Render::ModelInfo &Render::InfoFor(const Model *model)
{
    const auto found = modelInfo_.find(model);
    if (found != modelInfo_.end())
    {
        return found->second;
    }
    const ModelInfo info = {
        GetModelBoundingBox(*model),
        HasNormalMap(*model),
        model->skeleton.boneCount > 0
    };
    return modelInfo_.emplace(model, info).first->second;
}

const Model *Render::SelectLod(
    const ge::SceneNode &node,
    const Model *base,
    float distance,
    bool shadowPass
)
{
    if (node.meshPath.empty())
    {
        return base;
    }
    const auto lods = meshLods_.find(node.meshPath);
    if (lods == meshLods_.end() || lods->second.empty())
    {
        return base;
    }
    if (shadowPass)
    {
        return &lods->second.back();
    }
    int level = 0;
    for (const float limit : lodDistances)
    {
        if (distance < limit)
        {
            break;
        }
        ++level;
    }
    if (level == 0)
    {
        return base;
    }
    const int index = std::min(level, static_cast<int>(lods->second.size())) - 1;
    return &lods->second[static_cast<std::size_t>(index)];
}

void Render::SetAllModelShaders(ge::Shader &shader)
{
    SetModelShader(partModel_, shader);
    for (auto &entry : meshLods_)
    {
        for (Model &lod : entry.second)
        {
            for (int materialIndex = 0; materialIndex < lod.materialCount; ++materialIndex)
            {
                lod.materials[materialIndex].shader = {rlGetShaderIdDefault(), nullptr};
            }
            UnloadModel(lod);
        }
    }
    meshLods_.clear();
    modelInfo_.clear();

    for (auto &entry : meshModels_)
    {
        SetModelShader(entry.second, shader);
    }
    for (auto &entry : meshLods_)
    {
        for (Model &lod : entry.second)
        {
            SetModelShader(lod, shader);
        }
    }
}

void Render::DrawShadowCasters(
    const ge::SceneNode &workspace,
    const ge::Frustum &frustum
)
{
    for (const ge::SceneNode &node : workspace.children)
    {
        if (node.type != ge::SceneNodeType::Part)
        {
            continue;
        }
        const Model *base = GetPartModel(node, partModel_, meshModels_);
        if (base == nullptr)
        {
            continue;
        }
        const ModelInfo &baseInfo = InfoFor(base);
        if (!baseInfo.skinned)
        {
            Vector3 low;
            Vector3 high;
            WorldBox(node, baseInfo.box, low, high);
            if (!BoxInFrustum(frustum, low, high))
            {
                continue;
            }
        }
        const Model *model = SelectLod(node, base, 0.0f, true);
        const int useSkinning = InfoFor(model).skinned;
        shadowShader_.SetValue(shadowSkinningLocation_, &useSkinning, SHADER_UNIFORM_INT);
        SetBoneMatrices(shadowShader_, shadowBoneMatricesLocations_, *model);
        DrawModelEx(*model, node.position, {0.0f, 1.0f, 0.0f}, 0.0f, node.size, WHITE);
    }
}

Model *Render::FindSceneModel(const std::string &meshPath)
{
    const auto model = meshModels_.find(meshPath);
    return model != meshModels_.end() ? &model->second : nullptr;
}

bool Render::ShouldClose() const
{
    return !windowReady_ || WindowShouldClose();
}

bool Render::InitializeResources()
{
    if (!skyboxShader_.Load(
            "assets/shaders/skybox.vs",
            "assets/shaders/skybox.fs"))
    {
        TraceLog(LOG_ERROR, "Failed to load skybox shader");
        return false;
    }

    skyTexture_ = LoadTexture("assets/skys/puffy/blue-02.png");
    if (skyTexture_.id == 0)
    {
        TraceLog(LOG_ERROR, "Failed to load skybox panorama");
        return false;
    }
    GenTextureMipmaps(&skyTexture_);
    SetTextureFilter(skyTexture_, TEXTURE_FILTER_TRILINEAR);

    skybox_ = LoadModelFromMesh(GenMeshCube(2.0f, 2.0f, 2.0f));
    if (skybox_.meshCount == 0 || skybox_.materialCount == 0)
    {
        if (skybox_.meshCount > 0)
        {
            UnloadModel(skybox_);
            skybox_ = {};
        }
        TraceLog(LOG_ERROR, "Failed to create skybox mesh");
        return false;
    }

    skybox_.materials[0].shader = skyboxShader_.GetRaylibShader();
    SetMaterialTexture(&skybox_.materials[0], MATERIAL_MAP_DIFFUSE, skyTexture_);
    skyboxReady_ = true;

    lightCamera_ = {
        Vector3Scale(sunDirection, 20.0f),
        {0.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f},
        30.0f,
        CAMERA_ORTHOGRAPHIC
    };

    if (!lightingShader_.Load(
            "assets/shaders/lighting.vs",
            "assets/shaders/lighting.fs"))
    {
        TraceLog(LOG_ERROR, "Failed to load lighting shader");
        return false;
    }

    if (!shadowShader_.Load(
            "assets/shaders/shadow_depth.vs",
            "assets/shaders/shadow_depth.fs"))
    {
        TraceLog(LOG_ERROR, "Failed to load shadow depth shader");
        return false;
    }

    shadowMap_.id = rlLoadFramebuffer();
    shadowMap_.texture.id = rlLoadTexture(
        nullptr,
        shadowMapSize,
        shadowMapSize,
        RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8A8,
        1
    );
    shadowMap_.depth.id = rlLoadTextureDepth(shadowMapSize, shadowMapSize, false);
    if (shadowMap_.id == 0 ||
        shadowMap_.texture.id == 0 ||
        shadowMap_.depth.id == 0)
    {
        TraceLog(LOG_ERROR, "Failed to allocate shadow map textures");
        if (shadowMap_.id != 0)
        {
            rlUnloadFramebuffer(shadowMap_.id);
        }
        if (shadowMap_.texture.id != 0)
        {
            rlUnloadTexture(shadowMap_.texture.id);
        }
        if (shadowMap_.depth.id != 0)
        {
            rlUnloadTexture(shadowMap_.depth.id);
        }
        shadowMap_ = {};
        return false;
    }

    shadowMap_.texture.width = shadowMapSize;
    shadowMap_.texture.height = shadowMapSize;
    shadowMap_.texture.mipmaps = 1;
    shadowMap_.texture.format = RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
    shadowMap_.depth.width = shadowMapSize;
    shadowMap_.depth.height = shadowMapSize;

    rlFramebufferAttach(
        shadowMap_.id,
        shadowMap_.texture.id,
        RL_ATTACHMENT_COLOR_CHANNEL0,
        RL_ATTACHMENT_TEXTURE2D,
        0
    );
    rlFramebufferAttach(
        shadowMap_.id,
        shadowMap_.depth.id,
        RL_ATTACHMENT_DEPTH,
        RL_ATTACHMENT_TEXTURE2D,
        0
    );
    if (!rlFramebufferComplete(shadowMap_.id))
    {
        TraceLog(LOG_ERROR, "Shadow map framebuffer is incomplete");
        rlUnloadFramebuffer(shadowMap_.id);
        rlUnloadTexture(shadowMap_.texture.id);
        rlUnloadTexture(shadowMap_.depth.id);
        shadowMap_ = {};
        return false;
    }

    shadowMapReady_ = true;

    lightingShaderLocations_.lightDirection = lightingShader_.GetLocation("lightDirection");
    lightingShaderLocations_.ambient = lightingShader_.GetLocation("ambient");
    lightingShaderLocations_.lightViewProjection = lightingShader_.GetLocation("lightViewProjection");
    lightingShaderLocations_.shadowMap = lightingShader_.GetLocation("shadowMap");
    lightingShaderLocations_.receiveShadows =
        lightingShader_.GetLocation("receiveShadows");
    lightingShaderLocations_.cameraPosition = lightingShader_.GetLocation("cameraPosition");
    lightingShaderLocations_.materialAmbient = lightingShader_.GetLocation("materialAmbient");
    lightingShaderLocations_.materialDiffuse = lightingShader_.GetLocation("materialDiffuse");
    lightingShaderLocations_.materialSpecular = lightingShader_.GetLocation("materialSpecular");
    lightingShaderLocations_.materialShininess = lightingShader_.GetLocation("materialShininess");
    lightingShaderLocations_.environmentMap = lightingShader_.GetLocation("environmentMap");
    lightingShaderLocations_.environmentStrength = lightingShader_.GetLocation("environmentStrength");
    lightingShaderLocations_.skinning = lightingShader_.GetLocation("useSkinning");
    lightingShaderLocations_.normalMapping = lightingShader_.GetLocation("useNormalMap");
    lightingShaderLocations_.inverseScaleSquared =
        lightingShader_.GetLocation("inverseScaleSquared");
    shadowSkinningLocation_ = shadowShader_.GetLocation("useSkinning");
    for (int boneIndex = 0; boneIndex < ge::maxSkinningBones; ++boneIndex)
    {
        char uniformName[32];
        std::snprintf(
            uniformName,
            sizeof(uniformName),
            "boneMatrices[%d]",
            boneIndex
        );
        lightingShaderLocations_.boneMatricesLocations[boneIndex] =
            lightingShader_.GetLocation(uniformName);
        shadowBoneMatricesLocations_[boneIndex] =
            shadowShader_.GetLocation(uniformName);
    }

    TraceLog(
        LOG_INFO,
        "Lighting uniforms: lightDirection=%d ambient=%d lightViewProjection=%d shadowMap=%d cameraPosition=%d materialAmbient=%d materialDiffuse=%d materialSpecular=%d materialShininess=%d environmentMap=%d environmentStrength=%d",
        lightingShaderLocations_.lightDirection,
        lightingShaderLocations_.ambient,
        lightingShaderLocations_.lightViewProjection,
        lightingShaderLocations_.shadowMap,
        lightingShaderLocations_.cameraPosition,
        lightingShaderLocations_.materialAmbient,
        lightingShaderLocations_.materialDiffuse,
        lightingShaderLocations_.materialSpecular,
        lightingShaderLocations_.materialShininess,
        lightingShaderLocations_.environmentMap,
        lightingShaderLocations_.environmentStrength
    );

    const float ambient[] = {0.22f, 0.24f, 0.30f, 1.0f};
    lightingShader_.SetValue(
        lightingShaderLocations_.ambient,
        ambient,
        SHADER_UNIFORM_VEC4
    );
    lightingShader_.SetValue(
        lightingShaderLocations_.lightDirection,
        &sunDirection,
        SHADER_UNIFORM_VEC3
    );

    partModel_ = LoadModelFromMesh(GenMeshCube(1.0f, 1.0f, 1.0f));
    if (partModel_.meshCount == 0 || partModel_.materialCount == 0)
    {
        if (partModel_.meshCount > 0)
        {
            UnloadModel(partModel_);
            partModel_ = {};
        }
        TraceLog(LOG_ERROR, "Failed to create scene part mesh");
        return false;
    }
    modelsReady_ = true;
    partModel_.materials[0].shader = lightingShader_.GetRaylibShader();

    return true;
}

void Render::Draw(
    const ge::Scene &scene,
    ge::ViewModel &viewModel,
    int magazineAmmo,
    int reserveAmmo,
    bool hudVisible,
    bool viewModelVisible
)
{
    const ge::SceneNode *workspace = scene.Workspace();
    const ge::SceneNode *cameraNode = scene.Camera();
    if (workspace == nullptr || cameraNode == nullptr)
    {
        TraceLog(LOG_ERROR, "The loaded map lost its workspace or camera");
        return;
    }

    const float noBoneWeights[] = {0.0f, 0.0f, 0.0f, 0.0f};
    rlSetVertexAttributeDefault(
        RL_DEFAULT_SHADER_ATTRIB_LOCATION_BONEWEIGHTS,
        noBoneWeights,
        RL_SHADER_ATTRIB_VEC4,
        4
    );

    const Camera3D camera = {
        cameraNode->position,
        cameraNode->target,
        cameraNode->up,
        cameraNode->fieldOfView,
        CAMERA_PERSPECTIVE
    };

    BeginDrawing();
    ClearBackground({135, 190, 235, 255});

    if (frameCounter_++ % shadowUpdateInterval == 0)
    {
        UpdateLightCamera(lightCamera_, camera.position);
        SetAllModelShaders(shadowShader_);
        BeginTextureMode(shadowMap_);
        ClearBackground(WHITE);
        BeginMode3D(lightCamera_);
        lightViewProjection_ = MatrixMultiply(
            rlGetMatrixModelview(),
            rlGetMatrixProjection()
        );
        rlSetCullFace(RL_CULL_FACE_FRONT);
        DrawShadowCasters(*workspace, ExtractFrustum(lightViewProjection_));
        rlSetCullFace(RL_CULL_FACE_BACK);
        EndMode3D();
        EndTextureMode();
        SetAllModelShaders(lightingShader_);
    }

    SetShaderValueMatrix(
        lightingShader_.GetRaylibShader(),
        lightingShaderLocations_.lightViewProjection,
        lightViewProjection_
    );

    BeginMode3D(camera);
    const ge::Frustum frustum = ExtractFrustum(
        MatrixMultiply(rlGetMatrixModelview(), rlGetMatrixProjection())
    );
    const int receiveSceneShadows = 1;
    lightingShader_.SetValue(
        lightingShaderLocations_.receiveShadows,
        &receiveSceneShadows,
        SHADER_UNIFORM_INT
    );
    lightingShader_.SetValue(
        lightingShaderLocations_.cameraPosition,
        &camera.position,
        SHADER_UNIFORM_VEC3
    );
    rlDisableDepthMask();
    rlDisableBackfaceCulling();
    DrawModelEx(
        skybox_,
        camera.position,
        {0.0f, 1.0f, 0.0f},
        0.0f,
        {1.0f, 1.0f, 1.0f},
        WHITE
    );
    rlEnableBackfaceCulling();
    rlEnableDepthMask();

    for (const ge::SceneNode &node : workspace->children)
    {
        if (node.type != ge::SceneNodeType::Part)
        {
            continue;
        }

        lightingShader_.SetValue(
            lightingShaderLocations_.materialAmbient,
            &node.material.ambient,
            SHADER_UNIFORM_VEC3
        );
        lightingShader_.SetValue(
            lightingShaderLocations_.materialDiffuse,
            &node.material.diffuse,
            SHADER_UNIFORM_VEC3
        );
        lightingShader_.SetValue(
            lightingShaderLocations_.materialSpecular,
            &node.material.specular,
            SHADER_UNIFORM_VEC3
        );
        lightingShader_.SetValue(
            lightingShaderLocations_.materialShininess,
            &node.material.shininess,
            SHADER_UNIFORM_FLOAT
        );
        lightingShader_.SetValue(
            lightingShaderLocations_.environmentStrength,
            &node.material.environmentStrength,
            SHADER_UNIFORM_FLOAT
        );

        rlActiveTextureSlot(environmentSlot);
        rlEnableTexture(skyTexture_.id);
        SetShaderValue(
            lightingShader_.GetRaylibShader(),
            lightingShaderLocations_.environmentMap,
            &environmentSlot,
            SHADER_UNIFORM_INT
        );

        rlActiveTextureSlot(shadowSlot);
        rlEnableTexture(shadowMap_.depth.id);
        SetShaderValue(
            lightingShader_.GetRaylibShader(),
            lightingShaderLocations_.shadowMap,
            &shadowSlot,
            SHADER_UNIFORM_INT
        );

        const Model *base = GetPartModel(node, partModel_, meshModels_);
        if (base == nullptr)
        {
            continue;
        }
        const ModelInfo &baseInfo = InfoFor(base);
        Vector3 low;
        Vector3 high;
        WorldBox(node, baseInfo.box, low, high);
        if (!baseInfo.skinned && !BoxInFrustum(frustum, low, high))
        {
            continue;
        }
        const Vector3 center = {
            (low.x + high.x) * 0.5f,
            (low.y + high.y) * 0.5f,
            (low.z + high.z) * 0.5f
        };
        const Model *model = SelectLod(
            node,
            base,
            Vector3Distance(camera.position, center),
            false
        );
        const ModelInfo &drawInfo = InfoFor(model);
        const Vector3 inverseScaleSquared = {
            1.0f / std::max(node.size.x * node.size.x, 0.000001f),
            1.0f / std::max(node.size.y * node.size.y, 0.000001f),
            1.0f / std::max(node.size.z * node.size.z, 0.000001f)
        };
        lightingShader_.SetValue(
            lightingShaderLocations_.inverseScaleSquared,
            &inverseScaleSquared,
            SHADER_UNIFORM_VEC3
        );
        const int useSkinning = drawInfo.skinned;
        lightingShader_.SetValue(
            lightingShaderLocations_.skinning,
            &useSkinning,
            SHADER_UNIFORM_INT
        );
        const int useNormalMap = drawInfo.normalMap;
        lightingShader_.SetValue(
            lightingShaderLocations_.normalMapping,
            &useNormalMap,
            SHADER_UNIFORM_INT
        );
        SetBoneMatrices(
            lightingShader_,
            lightingShaderLocations_.boneMatricesLocations,
            *model
        );
        DrawModelEx(
            *model,
            node.position,
            {0.0f, 1.0f, 0.0f},
            0.0f,
            node.size,
            WHITE
        );
    }

    EndMode3D();

    Model &viewModelModel = viewModel.GetModel();
    SetModelShader(viewModelModel, lightingShader_);
    const int viewModelReceivesShadows = 0;
    lightingShader_.SetValue(
        lightingShaderLocations_.receiveShadows,
        &viewModelReceivesShadows,
        SHADER_UNIFORM_INT
    );
    const Camera3D &viewModelCamera = viewModel.GetCamera();
    lightingShader_.SetValue(
        lightingShaderLocations_.cameraPosition,
        &viewModelCamera.position,
        SHADER_UNIFORM_VEC3
    );
    const float viewModelAmbient[] = {0.55f, 0.55f, 0.55f, 1.0f};
    lightingShader_.SetValue(
        lightingShaderLocations_.ambient,
        viewModelAmbient,
        SHADER_UNIFORM_VEC4
    );
    const Vector3 viewModelMaterialAmbient = {0.65f, 0.65f, 0.65f};
    const Vector3 viewModelMaterialDiffuse = {1.0f, 1.0f, 1.0f};
    const Vector3 viewModelMaterialSpecular = {0.35f, 0.35f, 0.35f};
    const float viewModelShininess = 32.0f;
    const float viewModelEnvironmentStrength = 0.12f;
    lightingShader_.SetValue(
        lightingShaderLocations_.materialAmbient,
        &viewModelMaterialAmbient,
        SHADER_UNIFORM_VEC3
    );
    lightingShader_.SetValue(
        lightingShaderLocations_.materialDiffuse,
        &viewModelMaterialDiffuse,
        SHADER_UNIFORM_VEC3
    );
    lightingShader_.SetValue(
        lightingShaderLocations_.materialSpecular,
        &viewModelMaterialSpecular,
        SHADER_UNIFORM_VEC3
    );
    lightingShader_.SetValue(
        lightingShaderLocations_.materialShininess,
        &viewModelShininess,
        SHADER_UNIFORM_FLOAT
    );
    lightingShader_.SetValue(
        lightingShaderLocations_.environmentStrength,
        &viewModelEnvironmentStrength,
        SHADER_UNIFORM_FLOAT
    );
    const int viewModelUsesSkinning =
        viewModelModel.skeleton.boneCount > 0;
    lightingShader_.SetValue(
        lightingShaderLocations_.skinning,
        &viewModelUsesSkinning,
        SHADER_UNIFORM_INT
    );
    const int viewModelUsesNormalMap = HasNormalMap(viewModelModel);
    lightingShader_.SetValue(
        lightingShaderLocations_.normalMapping,
        &viewModelUsesNormalMap,
        SHADER_UNIFORM_INT
    );
    SetBoneMatrices(
        lightingShader_,
        lightingShaderLocations_.boneMatricesLocations,
        viewModelModel
    );

    rlActiveTextureSlot(environmentSlot);
    rlEnableTexture(skyTexture_.id);
    SetShaderValue(
        lightingShader_.GetRaylibShader(),
        lightingShaderLocations_.environmentMap,
        &environmentSlot,
        SHADER_UNIFORM_INT
    );
    rlActiveTextureSlot(shadowSlot);
    rlEnableTexture(shadowMap_.depth.id);
    SetShaderValue(
        lightingShader_.GetRaylibShader(),
        lightingShaderLocations_.shadowMap,
        &shadowSlot,
        SHADER_UNIFORM_INT
    );

    if (viewModelVisible)
    {
        const Vector3 unitScale = {1.0f, 1.0f, 1.0f};
        lightingShader_.SetValue(
            lightingShaderLocations_.inverseScaleSquared,
            &unitScale,
            SHADER_UNIFORM_VEC3
        );
        BeginMode3D(viewModelCamera);
        Vector3 viewModelRotationAxis = {0.0f, 1.0f, 0.0f};
        float viewModelRotationAngle = 0.0f;
        QuaternionToAxisAngle(
            viewModel.GetRotation(),
            &viewModelRotationAxis,
            &viewModelRotationAngle
        );
        DrawModelEx(
            viewModelModel,
            viewModel.GetPosition(),
            viewModelRotationAxis,
            viewModelRotationAngle * RAD2DEG,
            {1.0f, 1.0f, 1.0f},
            WHITE
        );
        rlDrawRenderBatchActive();
        EndMode3D();
    }

    DrawSunLensFlare(camera);
    if (hudVisible)
    {
        const int panelX = GetScreenWidth() - 210;
        const int panelY = GetScreenHeight() - 76;
        DrawRectangle(panelX, panelY, 190, 56, {0, 0, 0, 170});
        DrawRectangleLines(panelX, panelY, 190, 56, Fade(WHITE, 0.8f));
        DrawText("AMMO", panelX + 12, panelY + 9, 14, LIGHTGRAY);
        DrawText(
            TextFormat(
                "%02d / %03d",
                magazineAmmo,
                reserveAmmo
            ),
            panelX + 72,
            panelY + 8,
            26,
            WHITE
        );
    }
    DrawFPS(GetScreenWidth() - 90, 20);
    DrawText("WASD: move   Mouse: look   Space: jump", 20, 20, 18, WHITE);
    EndDrawing();
}

void Render::Shutdown()
{
    if (skyboxReady_)
    {
        skybox_.materials[0].shader = {rlGetShaderIdDefault(), nullptr};
        skybox_.materials[0].maps[MATERIAL_MAP_DIFFUSE].texture.id = rlGetTextureIdDefault();
        UnloadModel(skybox_);
        skybox_ = {};
        skyboxReady_ = false;
    }

    if (modelsReady_)
    {
        partModel_.materials[0].shader = {rlGetShaderIdDefault(), nullptr};
        UnloadModel(partModel_);
        partModel_ = {};
        modelsReady_ = false;
    }

    for (auto &entry : meshModels_)
    {
        Model &model = entry.second;
        for (int materialIndex = 0; materialIndex < model.materialCount; ++materialIndex)
        {
            model.materials[materialIndex].shader = {rlGetShaderIdDefault(), nullptr};
        }
        UnloadModel(model);
    }
    meshModels_.clear();

    if (skyTexture_.id != 0)
    {
        UnloadTexture(skyTexture_);
        skyTexture_ = {};
    }

    if (shadowMapReady_)
    {
        rlUnloadFramebuffer(shadowMap_.id);
        rlUnloadTexture(shadowMap_.texture.id);
        rlUnloadTexture(shadowMap_.depth.id);
        shadowMap_ = {};
        shadowMapReady_ = false;
    }

    lightingShader_.Unload();
    shadowShader_.Unload();
    skyboxShader_.Unload();

    if (windowReady_)
    {
        CloseWindow();
        windowReady_ = false;
    }
}