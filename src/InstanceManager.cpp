#include "InstanceManager.h"

#include "Animation.h"

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#endif
#include "raymath.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#include <algorithm>
#include <functional>
#include <utility>
#include <vector>

namespace ge
{
namespace
{
Matrix PoseToMatrix(const Transform &pose)
{
    return MatrixMultiply(
        MatrixMultiply(
            MatrixTranslate(
                pose.translation.x,
                pose.translation.y,
                pose.translation.z
            ),
            QuaternionToMatrix(pose.rotation)
        ),
        MatrixScale(pose.scale.x, pose.scale.y, pose.scale.z)
    );
}
}

InstanceManager::InstanceManager(Scene &scene)
    : scene_(scene)
{
}

SceneNode *InstanceManager::FindByName(const std::string &name)
{
    return FindByName(*scene_.Root(), name);
}

const SceneNode *InstanceManager::FindByName(const std::string &name) const
{
    return FindByName(*scene_.Root(), name);
}

SceneNode *InstanceManager::FindByName(SceneNode &node, const std::string &name)
{
    if (node.name == name)
    {
        return &node;
    }

    for (SceneNode &child : node.children)
    {
        if (SceneNode *found = FindByName(child, name))
        {
            return found;
        }
    }

    return nullptr;
}

const SceneNode *InstanceManager::FindByName(
    const SceneNode &node,
    const std::string &name
)
{
    if (node.name == name)
    {
        return &node;
    }

    for (const SceneNode &child : node.children)
    {
        if (const SceneNode *found = FindByName(child, name))
        {
            return found;
        }
    }

    return nullptr;
}

bool InstanceManager::CreateBoneInstances(
    SceneNode &modelInstance,
    const Model &model,
    std::string &error
)
{
    const ModelSkeleton &skeleton = model.skeleton;
    if (skeleton.boneCount <= 0 ||
        skeleton.boneCount > maxSkinningBones ||
        skeleton.bones == nullptr ||
        skeleton.bindPose == nullptr)
    {
        error = "model instance '" + modelInstance.name + "' has no bindable skeleton";
        return false;
    }

    for (const SceneNode &child : modelInstance.children)
    {
        if (child.type == SceneNodeType::Bone)
        {
            error = "bone instances already exist for '" + modelInstance.name + "'";
            return false;
        }
    }

    bool hasSkinnedMesh = false;
    for (int meshIndex = 0; meshIndex < model.meshCount; ++meshIndex)
    {
        const Mesh &mesh = model.meshes[meshIndex];
        if (mesh.boneCount <= 0)
        {
            continue;
        }
        hasSkinnedMesh = true;
    }
    if (!hasSkinnedMesh)
    {
        error = "model has a skeleton but no mesh is bound to it";
        return false;
    }

    std::vector<std::string> boneNames;
    boneNames.reserve(static_cast<std::size_t>(skeleton.boneCount));
    for (int boneIndex = 0; boneIndex < skeleton.boneCount; ++boneIndex)
    {
        const BoneInfo &bone = skeleton.bones[boneIndex];
        const char *nameEnd = std::find(
            bone.name,
            bone.name + sizeof(bone.name),
            '\0'
        );
        boneNames.emplace_back(bone.name, nameEnd);
        if (boneNames.back().empty() ||
            bone.parent < -1 || bone.parent >= skeleton.boneCount ||
            bone.parent == boneIndex)
        {
            error = "model skeleton contains an invalid bone definition";
            return false;
        }
    }

    std::vector<int> visitState(static_cast<std::size_t>(skeleton.boneCount), 0);
    std::function<bool(int, SceneNode &)> buildBone =
        [&](int boneIndex, SceneNode &instance)
        {
            int &state = visitState[static_cast<std::size_t>(boneIndex)];
            if (state != 0)
            {
                error = "model skeleton contains a cyclic bone hierarchy";
                return false;
            }
            state = 1;

            instance.type = SceneNodeType::Bone;
            instance.name = boneNames[static_cast<std::size_t>(boneIndex)];
            instance.boneIndex = boneIndex;
            const Transform &bindTransform = skeleton.bindPose[boneIndex];
            instance.position = bindTransform.translation;
            instance.rotation = bindTransform.rotation;
            instance.size = bindTransform.scale;

            for (int childIndex = 0; childIndex < skeleton.boneCount; ++childIndex)
            {
                if (skeleton.bones[childIndex].parent != boneIndex)
                {
                    continue;
                }

                SceneNode child;
                if (!buildBone(childIndex, child))
                {
                    return false;
                }
                instance.children.push_back(std::move(child));
            }

            state = 2;
            return true;
        };

    std::vector<SceneNode> roots;
    for (int boneIndex = 0; boneIndex < skeleton.boneCount; ++boneIndex)
    {
        if (skeleton.bones[boneIndex].parent >= 0)
        {
            continue;
        }

        SceneNode rootBone;
        if (!buildBone(boneIndex, rootBone))
        {
            return false;
        }
        roots.push_back(std::move(rootBone));
    }

    if (std::find(visitState.begin(), visitState.end(), 0) != visitState.end())
    {
        error = "model skeleton contains bones without a root";
        return false;
    }

    for (SceneNode &rootBone : roots)
    {
        modelInstance.children.push_back(std::move(rootBone));
    }

    auto linkParents = [&](auto &&self, SceneNode &node, SceneNode *parent) -> void
    {
        node.parent = parent;
        node.parentName = parent != nullptr ? parent->name : std::string();
        for (SceneNode &child : node.children)
        {
            self(self, child, &node);
        }
    };
    for (SceneNode &child : modelInstance.children)
    {
        if (child.type == SceneNodeType::Bone)
        {
            linkParents(linkParents, child, &modelInstance);
        }
    }

    UpdateBoneInstances(modelInstance, model);
    error.clear();
    return true;
}

void InstanceManager::UpdateBoneInstances(
    SceneNode &modelInstance,
    const Model &model
) const
{
    for (SceneNode &child : modelInstance.children)
    {
        if (child.type == SceneNodeType::Bone)
        {
            UpdateBoneSubtree(child, model);
        }
    }
}

void InstanceManager::UpdateBoneSubtree(SceneNode &node, const Model &model)
{
    if (model.currentPose != nullptr &&
        node.boneIndex >= 0 && node.boneIndex < model.skeleton.boneCount)
    {
        // raylib stores animation poses in parent-combined space.
        Matrix localPose = PoseToMatrix(model.currentPose[node.boneIndex]);
        const int parentIndex = model.skeleton.bones[node.boneIndex].parent;
        if (parentIndex >= 0 && parentIndex < model.skeleton.boneCount)
        {
            localPose = MatrixMultiply(
                localPose,
                MatrixInvert(PoseToMatrix(model.currentPose[parentIndex]))
            );
        }

        MatrixDecompose(
            localPose,
            &node.position,
            &node.rotation,
            &node.size
        );
    }

    for (SceneNode &child : node.children)
    {
        if (child.type == SceneNodeType::Bone)
        {
            UpdateBoneSubtree(child, model);
        }
    }
}
}
