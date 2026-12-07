#pragma once

#include "raylib.h"

#include <deque>
#include <string>
#include <vector>

namespace ge
{
enum class SceneNodeType
{
    Scene,
    Game,
    Workspace,
    Material,
    Part,
    Camera,
    Animator,
    Bone
};

enum class MaterialType
{
    Plastic,
    SmoothPlastic,
    Metal
};

struct Material
{
    MaterialType type = MaterialType::Plastic;
    Vector3 ambient{0.1f, 0.1f, 0.1f};
    Vector3 diffuse{1.0f, 1.0f, 1.0f};
    Vector3 specular{0.2f, 0.2f, 0.2f};
    float shininess = 32.0f;
    float environmentStrength = 0.0f;
};

struct SceneNode
{
    SceneNodeType type = SceneNodeType::Scene;
    std::string name;
    std::string parentName;
    SceneNode *parent = nullptr;
    Vector3 position{};
    Quaternion rotation{0.0f, 0.0f, 0.0f, 1.0f};
    Vector3 size{1.0f, 1.0f, 1.0f};
    int boneIndex = -1;
    std::string meshPath;
    std::string materialName;
    std::vector<std::string> scriptPaths;
    bool anchored = false;
    bool canCollide = true;
    Vector3 velocity{};
    float friction = 0.5f;
    float elasticity = 0.0f;
    float gravity = 25.0f;
    Material material{};
    Vector3 target{};
    Vector3 up{0.0f, 1.0f, 0.0f};
    float fieldOfView = 45.0f;
    std::vector<std::string> animationSequence;
    std::deque<SceneNode> children;
};

class Scene
{
public:
    Scene();

    bool LoadMap(const std::string &path, std::string &error);
    SceneNode *Root();
    const SceneNode *Root() const;
    SceneNode *Workspace();
    const SceneNode *Workspace() const;
    SceneNode *Camera();
    const SceneNode *Camera() const;

private:
    SceneNode root_;
};
}
