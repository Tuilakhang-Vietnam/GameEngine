#pragma once

#include "Animation.h"

#include <string>

namespace ge
{
class ViewModel
{
public:
    ViewModel() = default;
    ~ViewModel();

    ViewModel(const ViewModel &) = delete;
    ViewModel &operator=(const ViewModel &) = delete;

    bool Load(
        const std::string &modelPath,
        std::string &error
    );
    void Update(
        const Camera3D &worldCamera,
        const Vector3 &positionOffset,
        const Vector3 &rotationOffsetDegrees,
        float fieldOfView,
        float deltaTime
    );
    bool PlayAnimation(const std::string &animationName, bool loop = false);
    bool StopAnimation(const std::string &animationName);
    bool HoldAnimationAtEnd(const std::string &animationName);
    bool IsAnimationFinished() const;
    bool IsAnimationPlaying(const std::string &animationName) const;
    bool HasAnimation(const std::string &animationName) const;
    float GetAnimationLength(const std::string &animationName) const;
    std::string GetCurrentAnimationName() const;
    void Unload();

    Model &GetModel();
    const Camera3D &GetCamera() const;
    Vector3 GetPosition() const;
    Quaternion GetRotation() const;

private:
    Model model_{};
    Animator animator_;
    Camera3D camera_{};
    Vector3 position_{};
    Quaternion rotation_{0.0f, 0.0f, 0.0f, 1.0f};
    int cameraBoneIndex_ = -1;
    bool loaded_ = false;
};
}
