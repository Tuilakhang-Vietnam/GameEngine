#pragma once

#include "Scene.h"

#include <string>

namespace ge
{
class InstanceManager
{
public:
    explicit InstanceManager(Scene &scene);

    SceneNode *FindByName(const std::string &name);
    const SceneNode *FindByName(const std::string &name) const;
    bool CreateBoneInstances(
        SceneNode &modelInstance,
        const Model &model,
        std::string &error
    );
    void UpdateBoneInstances(SceneNode &modelInstance, const Model &model) const;

private:
    static SceneNode *FindByName(SceneNode &node, const std::string &name);
    static const SceneNode *FindByName(
        const SceneNode &node,
        const std::string &name
    );
    static void UpdateBoneSubtree(SceneNode &node, const Model &model);

    Scene &scene_;
};
}
