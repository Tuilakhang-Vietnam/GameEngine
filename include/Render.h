#pragma once

#include "Animation.h"
#include "Arguments.h"
#include "Scene.h"
#include "Shader.h"
#include "ViewModel.h"

#include <array>
#include <string>
#include <unordered_map>
#include <vector>

namespace ge
{
struct Frustum
{
    Vector4 planes[6];
};
}

class Render
{
public:
    Render();
    ~Render();

    Render(const Render &) = delete;
    Render &operator=(const Render &) = delete;

    bool Initialize(const ge::Arguments &arguments);
    bool LoadSceneModels(const ge::Scene &scene);
    Model *FindSceneModel(const std::string &meshPath);
    bool ShouldClose() const;
    void Draw(
        const ge::Scene &scene,
        ge::ViewModel &viewModel,
        int magazineAmmo,
        int reserveAmmo,
        bool hudVisible,
        bool viewModelVisible
    );
    void Shutdown();

private:
    bool InitializeResources();
    struct ModelInfo
    {
        BoundingBox box;
        bool normalMap;
        bool skinned;
    };

    const ModelInfo &InfoFor(const Model *model);
    const Model *SelectLod(
        const ge::SceneNode &node,
        const Model *base,
        float distance,
        bool shadowPass
    );
    void SetAllModelShaders(ge::Shader &shader);
    void DrawShadowCasters(
        const ge::SceneNode &workspace,
        const ge::Frustum &frustum
    );

    Camera3D lightCamera_{};
    Model partModel_{};
    std::unordered_map<std::string, Model> meshModels_;
    std::unordered_map<std::string, std::vector<Model>> meshLods_;
    std::unordered_map<const Model *, ModelInfo> modelInfo_;
    unsigned frameCounter_ = 0;
    Model skybox_{};
    ge::Shader lightingShader_;
    ge::Shader shadowShader_;
    ge::Shader skyboxShader_;
    RenderTexture2D shadowMap_{};
    Texture2D skyTexture_{};
    Matrix lightViewProjection_{};
    bool windowReady_ = false;
    bool modelsReady_ = false;
    bool skyboxReady_ = false;
    bool shadowMapReady_ = false;
    int shadowSkinningLocation_ = -1;
    std::array<int, ge::maxSkinningBones> shadowBoneMatricesLocations_{};

    struct LightingShaderLocations
    {
        int lightDirection = -1;
        int ambient = -1;
        int lightViewProjection = -1;
        int shadowMap = -1;
        int receiveShadows = -1;
        int cameraPosition = -1;
        int materialAmbient = -1;
        int materialDiffuse = -1;
        int materialSpecular = -1;
        int materialShininess = -1;
        int environmentMap = -1;
        int environmentStrength = -1;
        int skinning = -1;
        int normalMapping = -1;
        int inverseScaleSquared = -1;
        std::array<int, ge::maxSkinningBones> boneMatricesLocations{};
    };

    LightingShaderLocations lightingShaderLocations_;
};