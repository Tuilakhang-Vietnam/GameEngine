#include "ViewModel.h"

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#endif
#include "raymath.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#include <cstring>

namespace ge
{
ViewModel::~ViewModel()
{
    Unload();
}

bool ViewModel::Load(
    const std::string &modelPath,
    std::string &error
)
{
    Unload();

    model_ = LoadModel(modelPath.c_str());
    if (model_.meshCount <= 0 ||
        model_.meshes == nullptr ||
        model_.materialCount <= 0 ||
        model_.materials == nullptr ||
        model_.meshMaterial == nullptr ||
        model_.skeleton.boneCount <= 0 ||
        model_.skeleton.bones == nullptr ||
        model_.skeleton.bindPose == nullptr ||
        model_.currentPose == nullptr ||
        model_.boneMatrices == nullptr)
    {
        Unload();
        error = "viewmodel '" + modelPath + "' is not a valid animated model";
        return false;
    }

    if (!animator_.Load(modelPath, model_, error))
    {
        UnloadModel(model_);
        model_ = {};
        return false;
    }

    for (int boneIndex = 0; boneIndex < model_.skeleton.boneCount; ++boneIndex)
    {
        if (std::strncmp(
                model_.skeleton.bones[boneIndex].name,
                "FPS_Camera_j_01",
                sizeof(model_.skeleton.bones[boneIndex].name)
            ) == 0)
        {
            cameraBoneIndex_ = boneIndex;
            break;
        }
    }
    if (cameraBoneIndex_ < 0)
    {
        animator_.Unload();
        UnloadModel(model_);
        model_ = {};
        error = "viewmodel rig has no FPS_Camera_j_01 bone";
        return false;
    }

    const Vector3 cameraBonePosition =
        model_.skeleton.bindPose[cameraBoneIndex_].translation;
    model_.transform = MatrixMultiply(
        model_.transform,
        MatrixTranslate(
            -cameraBonePosition.x,
            -cameraBonePosition.y,
            -cameraBonePosition.z
        )
    );

    loaded_ = true;
    error.clear();
    return true;
}

void ViewModel::Update(
    const Camera3D &worldCamera,
    const Vector3 &positionOffset,
    const Vector3 &rotationOffsetDegrees,
    float fieldOfView,
    float deltaTime
)
{
    if (!loaded_)
    {
        return;
    }

    camera_ = worldCamera;
    camera_.fovy = fieldOfView;
    animator_.Update(deltaTime);

    const Vector3 forward = Vector3Normalize(
        Vector3Subtract(worldCamera.target, worldCamera.position)
    );
    const Vector3 right = Vector3Normalize(
        Vector3CrossProduct(forward, worldCamera.up)
    );
    const Vector3 up = Vector3Normalize(
        Vector3CrossProduct(right, forward)
    );

    Matrix orientation = MatrixIdentity();
    orientation.m0 = forward.x;
    orientation.m1 = forward.y;
    orientation.m2 = forward.z;
    orientation.m4 = up.x;
    orientation.m5 = up.y;
    orientation.m6 = up.z;
    orientation.m8 = right.x;
    orientation.m9 = right.y;
    orientation.m10 = right.z;
    const Quaternion cameraRotation = QuaternionFromMatrix(orientation);
    const Quaternion rootRotationOffset = QuaternionFromEuler(
        rotationOffsetDegrees.x * DEG2RAD,
        rotationOffsetDegrees.y * DEG2RAD,
        rotationOffsetDegrees.z * DEG2RAD
    );
    rotation_ = QuaternionMultiply(cameraRotation, rootRotationOffset);

    position_ = Vector3Add(
        worldCamera.position,
        Vector3Add(
            Vector3Scale(right, positionOffset.x),
            Vector3Add(
                Vector3Scale(up, positionOffset.y),
                Vector3Scale(forward, -positionOffset.z)
            )
        )
    );
}

bool ViewModel::PlayAnimation(const std::string &animationName, bool loop)
{
    return loaded_ && animator_.Play(animationName, loop);
}

bool ViewModel::StopAnimation(const std::string &animationName)
{
    return loaded_ && animator_.Stop(animationName);
}

bool ViewModel::HoldAnimationAtEnd(const std::string &animationName)
{
    return loaded_ && animator_.HoldAtEnd(animationName);
}

bool ViewModel::IsAnimationFinished() const
{
    return animator_.IsFinished();
}

bool ViewModel::IsAnimationPlaying(const std::string &animationName) const
{
    return loaded_ && animator_.IsPlaying(animationName);
}

bool ViewModel::HasAnimation(const std::string &animationName) const
{
    return loaded_ && animator_.GetLength(animationName) > 0.0f;
}

float ViewModel::GetAnimationLength(const std::string &animationName) const
{
    return loaded_ ? animator_.GetLength(animationName) : 0.0f;
}

std::string ViewModel::GetCurrentAnimationName() const
{
    return loaded_ ? animator_.GetCurrentAnimationName() : std::string();
}

void ViewModel::Unload()
{
    animator_.Unload();
    if (loaded_ || model_.meshCount > 0 || model_.materialCount > 0)
    {
        UnloadModel(model_);
    }
    model_ = {};
    cameraBoneIndex_ = -1;
    loaded_ = false;
}

Model &ViewModel::GetModel()
{
    return model_;
}

const Camera3D &ViewModel::GetCamera() const
{
    return camera_;
}

Vector3 ViewModel::GetPosition() const
{
    return position_;
}

Quaternion ViewModel::GetRotation() const
{
    return rotation_;
}
}
