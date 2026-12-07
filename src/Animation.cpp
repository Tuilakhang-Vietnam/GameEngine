#include "Animation.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <unordered_map>

#include "cgltf.h"

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#endif
#include "raymath.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace
{
struct AnimationTimeRange
{
    float startSeconds = 0.0f;
    float endSeconds = 0.0f;
};

bool ApplyInverseBindPose(
    const std::string &path,
    Model &model,
    std::unordered_map<std::string, AnimationTimeRange> &animationTimeRanges
)
{
    cgltf_options options = {};
    cgltf_data *data = nullptr;
    if (cgltf_parse_file(&options, path.c_str(), &data) != cgltf_result_success)
    {
        return false;
    }

    bool ok = false;
    if (cgltf_load_buffers(&options, data, path.c_str()) == cgltf_result_success &&
        data->skins_count > 0 &&
        data->skins[0].inverse_bind_matrices != nullptr &&
        static_cast<int>(data->skins[0].joints_count) == model.skeleton.boneCount)
    {
        const cgltf_skin &skin = data->skins[0];
        for (int i = 0; i < model.skeleton.boneCount; ++i)
        {
            float m[16];
            cgltf_accessor_read_float(skin.inverse_bind_matrices, i, m, 16);
            const Matrix inverseBind = {
                m[0], m[4], m[8],  m[12],
                m[1], m[5], m[9],  m[13],
                m[2], m[6], m[10], m[14],
                m[3], m[7], m[11], m[15]};

            Transform &bind = model.skeleton.bindPose[i];
            MatrixDecompose(
                MatrixInvert(inverseBind),
                &bind.translation,
                &bind.rotation,
                &bind.scale);
        }

        for (cgltf_size animationIndex = 0;
             animationIndex < data->animations_count;
             ++animationIndex)
        {
            const cgltf_animation &animation = data->animations[animationIndex];
            if (animation.name == nullptr)
            {
                continue;
            }

            AnimationTimeRange range = {
                std::numeric_limits<float>::max(),
                std::numeric_limits<float>::lowest()
            };
            for (cgltf_size samplerIndex = 0;
                 samplerIndex < animation.samplers_count;
                 ++samplerIndex)
            {
                const cgltf_accessor *input =
                    animation.samplers[samplerIndex].input;
                if (input == nullptr)
                {
                    continue;
                }

                for (cgltf_size keyIndex = 0; keyIndex < input->count; ++keyIndex)
                {
                    cgltf_float time = 0.0f;
                    if (!cgltf_accessor_read_float(input, keyIndex, &time, 1))
                    {
                        continue;
                    }
                    range.startSeconds = std::min(range.startSeconds, time);
                    range.endSeconds = std::max(range.endSeconds, time);
                }
            }

            if (std::isfinite(range.startSeconds) &&
                std::isfinite(range.endSeconds) &&
                range.startSeconds <= range.endSeconds)
            {
                animationTimeRanges.emplace(animation.name, range);
            }
        }
        ok = true;
    }

    cgltf_free(data);
    return ok;
}
}

namespace ge
{
Animator::~Animator()
{
    Unload();
}

bool Animator::Load(
    const std::string &modelPath,
    Model &model,
    std::string &error
)
{
    Unload();
    if (model.skeleton.boneCount <= 0 ||
        model.skeleton.boneCount > maxSkinningBones)
    {
        error = "model skeleton bone count is outside the GPU skinning limit";
        return false;
    }

    std::unordered_map<std::string, AnimationTimeRange> animationTimeRanges;
    if (!ApplyInverseBindPose(modelPath, model, animationTimeRanges))
    {
        error = "could not read inverse bind matrices from '" + modelPath + "'";
        return false;
    }

    ModelAnimation *loadedAnimations =
        LoadModelAnimations(modelPath.c_str(), &animationCount_);
    if (loadedAnimations == nullptr || animationCount_ <= 0)
    {
        if (loadedAnimations != nullptr)
        {
            UnloadModelAnimations(loadedAnimations, animationCount_);
        }
        animationCount_ = 0;
        error = "model has no loadable animations: '" + modelPath + "'";
        return false;
    }

    animations_ = loadedAnimations;
    model_ = &model;
    animationRanges_.resize(static_cast<std::size_t>(animationCount_));
    int firstAnimationIndex = -1;
    for (int animationIndex = 0; animationIndex < animationCount_; ++animationIndex)
    {
        const ModelAnimation &animation = animations_[animationIndex];
        if (animation.name[0] == '\0' ||
            animation.keyframeCount <= 0 ||
            !IsModelAnimationValid(model, animation))
        {
            continue;
        }

        const auto timeRange = animationTimeRanges.find(animation.name);
        if (timeRange == animationTimeRanges.end())
        {
            continue;
        }

        const float maxFrame =
            static_cast<float>(animation.keyframeCount - 1);
        const float startFrame = std::clamp(
            timeRange->second.startSeconds * framesPerSecond_,
            0.0f,
            maxFrame
        );
        const float endFrame = std::clamp(
            timeRange->second.endSeconds * framesPerSecond_,
            startFrame,
            maxFrame
        );
        animationRanges_[static_cast<std::size_t>(animationIndex)] =
            {startFrame, endFrame};
        animationIndices_.emplace(animation.name, animationIndex);
        if (firstAnimationIndex < 0)
        {
            firstAnimationIndex = animationIndex;
        }
    }

    if (firstAnimationIndex < 0)
    {
        error = "model has no valid named animations: '" + modelPath + "'";
        Unload();
        return false;
    }

    error.clear();
    currentAnimationIndex_ = firstAnimationIndex;
    finished_ = true;
    UpdateModelAnimation(
        model,
        animations_[currentAnimationIndex_],
        animationRanges_[static_cast<std::size_t>(currentAnimationIndex_)].startFrame
    );
    return true;
}

bool Animator::Play(const std::string &animationName, bool loop)
{
    if (model_ == nullptr || animations_ == nullptr)
    {
        return false;
    }

    const auto found = animationIndices_.find(animationName);
    if (found == animationIndices_.end())
    {
        return false;
    }

    currentAnimationIndex_ = found->second;
    elapsedSeconds_ = 0.0f;
    looping_ = loop;
    finished_ = false;
    UpdateModelAnimation(
        *model_,
        animations_[currentAnimationIndex_],
        animationRanges_[static_cast<std::size_t>(currentAnimationIndex_)].startFrame
    );
    return true;
}

bool Animator::Stop(const std::string &animationName)
{
    const auto found = animationIndices_.find(animationName);
    if (model_ == nullptr || found == animationIndices_.end() ||
        currentAnimationIndex_ != found->second)
    {
        return false;
    }

    const AnimationRange &range =
        animationRanges_[static_cast<std::size_t>(currentAnimationIndex_)];
    elapsedSeconds_ =
        (range.endFrame - range.startFrame) / framesPerSecond_;
    looping_ = false;
    finished_ = true;
    UpdateModelAnimation(
        *model_,
        animations_[currentAnimationIndex_],
        range.endFrame
    );
    return true;
}

bool Animator::HoldAtEnd(const std::string &animationName)
{
    if (model_ == nullptr || animations_ == nullptr)
    {
        return false;
    }

    const auto found = animationIndices_.find(animationName);
    if (found == animationIndices_.end())
    {
        return false;
    }

    currentAnimationIndex_ = found->second;
    const AnimationRange &range =
        animationRanges_[static_cast<std::size_t>(currentAnimationIndex_)];
    looping_ = false;
    finished_ = true;
    elapsedSeconds_ =
        (range.endFrame - range.startFrame) / framesPerSecond_;
    UpdateModelAnimation(
        *model_,
        animations_[currentAnimationIndex_],
        range.endFrame
    );
    return true;
}

bool Animator::IsPlaying(const std::string &animationName) const
{
    const auto found = animationIndices_.find(animationName);
    return found != animationIndices_.end() &&
        found->second == currentAnimationIndex_ &&
        !finished_;
}

float Animator::GetLength(const std::string &animationName) const
{
    const auto found = animationIndices_.find(animationName);
    if (found == animationIndices_.end())
    {
        return 0.0f;
    }
    const AnimationRange &range =
        animationRanges_[static_cast<std::size_t>(found->second)];
    return std::max(1.0f, range.endFrame - range.startFrame) /
        framesPerSecond_;
}

std::string Animator::GetCurrentAnimationName() const
{
    if (animations_ == nullptr || currentAnimationIndex_ < 0 ||
        currentAnimationIndex_ >= animationCount_)
    {
        return {};
    }
    return animations_[currentAnimationIndex_].name;
}

void Animator::Update(float deltaTime)
{
    if (model_ == nullptr || currentAnimationIndex_ < 0 || finished_ ||
        !std::isfinite(deltaTime) || deltaTime <= 0.0f)
    {
        return;
    }

    elapsedSeconds_ += deltaTime;
    const AnimationRange &range =
        animationRanges_[static_cast<std::size_t>(currentAnimationIndex_)];
    const float duration =
        std::max(1.0f, range.endFrame - range.startFrame) /
        framesPerSecond_;
    if (looping_)
    {
        elapsedSeconds_ = std::fmod(elapsedSeconds_, duration);
    }
    else if (elapsedSeconds_ >= duration)
    {
        elapsedSeconds_ = duration;
        finished_ = true;
    }

    const ModelAnimation &animation = animations_[currentAnimationIndex_];
    const float frame = finished_
        ? range.endFrame
        : std::clamp(
              range.startFrame + elapsedSeconds_ * framesPerSecond_,
              range.startFrame,
              range.endFrame);
    UpdateModelAnimation(*model_, animation, frame);
}

bool Animator::IsFinished() const
{
    return finished_;
}

void Animator::Unload()
{
    if (animations_ != nullptr)
    {
        UnloadModelAnimations(animations_, animationCount_);
    }

    model_ = nullptr;
    animations_ = nullptr;
    animationCount_ = 0;
    animationIndices_.clear();
    animationRanges_.clear();
    currentAnimationIndex_ = -1;
    elapsedSeconds_ = 0.0f;
    looping_ = true;
    finished_ = false;
}
}
