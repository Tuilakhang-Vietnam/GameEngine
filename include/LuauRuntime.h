#pragma once

#include "Players.h"
#include "Scene.h"

#include <memory>
#include <string>
#include <vector>

struct lua_State;

namespace ge
{
class ViewModel;

class LuauRuntime
{
public:
    LuauRuntime(Scene &scene, ViewModel &viewModel, Players &players);
    ~LuauRuntime();

    LuauRuntime(const LuauRuntime &) = delete;
    LuauRuntime &operator=(const LuauRuntime &) = delete;

    bool Initialize(std::string &error);
    bool RunScript(const std::string &path, SceneNode *parent, std::string &error);
    bool RunAttachedScripts(std::string &error);
    void Update(float deltaTime);
    void Shutdown();
    int GetMagazineAmmo() const;
    int GetReserveAmmo() const;
    bool IsHudVisible() const;
    bool IsViewModelVisible() const;
    void SetMagazineAmmo(int value);
    void SetReserveAmmo(int value);
    void SetHudVisible(bool visible);
    void SetViewModelVisible(bool visible);

private:
    bool RunAttachedScripts(SceneNode &node, std::string &error);
    void AddHeartbeatCallback(int reference);
    SceneNode *CreateDetachedPart();

    Scene &scene_;
    ViewModel &viewModel_;
    Players &players_;
    lua_State *state_ = nullptr;
    std::vector<int> heartbeatCallbacks_;
    std::vector<std::unique_ptr<SceneNode>> detachedInstances_;
    int magazineAmmo_ = 30;
    int reserveAmmo_ = 120;
    bool hudVisible_ = false;
    bool viewModelVisible_ = true;

    friend struct LuaRuntimeAccess;
};
}
