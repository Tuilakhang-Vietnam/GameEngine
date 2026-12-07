#pragma once

#include "raylib.h"

#include <cstddef>
#include <string>
#include <unordered_map>
#include <vector>

namespace ge
{
inline constexpr int maxSkinningBones = 56;

class Animator
{
public:
    Animator() = default;
    ~Animator();

    Animator(const Animator &) = delete;
    Animator &operator=(const Animator &) = delete;

    bool Load(
        const std::string &modelPath,
        Model &model,
        std::string &error
    );
    bool Play(const std::string &animationName, bool loop);
    bool Stop(const std::string &animationName);
    bool HoldAtEnd(const std::string &animationName);
    bool IsPlaying(const std::string &animationName) const;
    float GetLength(const std::string &animationName) const;
    std::string GetCurrentAnimationName() const;
    void Update(float deltaTime);
    bool IsFinished() const;
    void Unload();

private:
    static constexpr float framesPerSecond_ = 60.0f;

    Model *model_ = nullptr;
    ModelAnimation *animations_ = nullptr;
    int animationCount_ = 0;
    struct AnimationRange
    {
        float startFrame = 0.0f;
        float endFrame = 0.0f;
    };
    std::unordered_map<std::string, int> animationIndices_;
    std::vector<AnimationRange> animationRanges_;
    int currentAnimationIndex_ = -1;
    float elapsedSeconds_ = 0.0f;
    bool looping_ = true;
    bool finished_ = false;
};
}
