#include "LuauRuntime.h"

#include "ViewModel.h"
#include "lua.h"
#include "luacode.h"
#include "lualib.h"
#include "raylib.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <filesystem>
#include <cstring>
#include <string>
#include <utility>

namespace ge
{
struct LuaRuntimeAccess
{
    static Scene &SceneFor(LuauRuntime &runtime)
    {
        return runtime.scene_;
    }

    static ViewModel &ViewModelFor(LuauRuntime &runtime)
    {
        return runtime.viewModel_;
    }

    static Players &PlayersFor(LuauRuntime &runtime)
    {
        return runtime.players_;
    }

    static void AddHeartbeatCallback(LuauRuntime &runtime, int reference)
    {
        runtime.AddHeartbeatCallback(reference);
    }

    static SceneNode *CreateDetachedPart(LuauRuntime &runtime)
    {
        return runtime.CreateDetachedPart();
    }
};

namespace
{
constexpr const char *objectMetatable = "GameEngine.Instance";

enum class ObjectKind
{
    Node,
    Game,
    RunService,
    Input,
    Weapon,
    ViewModel,
    ViewModelCamera,
    Animator,
    Animation,
    AnimationTrack,
    Script,
    Signal,
    InstanceFactory,
    Players,
    Player,
    Character,
    Humanoid,
    RootPart
};

struct LuaObject
{
    LuauRuntime *runtime = nullptr;
    SceneNode *node = nullptr;
    Player *player = nullptr;
    ObjectKind kind = ObjectKind::Node;
    char animationName[128]{};
    bool looped = false;
};

LuaObject *CheckObject(lua_State *state, int index)
{
    return static_cast<LuaObject *>(
        luaL_checkudata(state, index, objectMetatable)
    );
}

void PushObject(
    lua_State *state,
    LuauRuntime *runtime,
    ObjectKind kind,
    SceneNode *node = nullptr
)
{
    auto *object = static_cast<LuaObject *>(
        lua_newuserdata(state, sizeof(LuaObject))
    );
    object->runtime = runtime;
    object->node = node;
    object->player = nullptr;
    object->kind = kind;
    object->animationName[0] = '\0';
    object->looped = false;
    lua_getfield(state, LUA_REGISTRYINDEX, objectMetatable);
    lua_setmetatable(state, -2);
}

void PushPlayerObject(
    lua_State *state,
    LuauRuntime *runtime,
    ObjectKind kind,
    Player *player
)
{
    PushObject(state, runtime, kind);
    CheckObject(state, -1)->player = player;
}

void PushAnimationObject(
    lua_State *state,
    LuauRuntime *runtime,
    ObjectKind kind,
    const char *name
)
{
    PushObject(state, runtime, kind);
    LuaObject *object = CheckObject(state, -1);
    std::strncpy(
        object->animationName,
        name,
        sizeof(object->animationName) - 1
    );
}

void PushFunction(lua_State *state, lua_CFunction function, const char *name)
{
    lua_pushcfunction(state, function, name);
}

SceneNode *FindChildByName(SceneNode *parent, const char *name)
{
    if (parent == nullptr)
    {
        return nullptr;
    }
    for (SceneNode &child : parent->children)
    {
        if (child.name == name)
        {
            return &child;
        }
    }
    return nullptr;
}

SceneNode *FindGame(Scene &scene)
{
    for (SceneNode &child : scene.Root()->children)
    {
        if (child.type == SceneNodeType::Game)
        {
            return &child;
        }
    }
    return nullptr;
}

SceneNode *CreateInstance(LuauRuntime &runtime, const char *className)
{
    if (std::string(className) != "Part")
    {
        return nullptr;
    }
    return LuaRuntimeAccess::CreateDetachedPart(runtime);
}

int Vector3New(lua_State *state)
{
    const float x = static_cast<float>(luaL_checknumber(state, 1));
    const float y = static_cast<float>(luaL_checknumber(state, 2));
    const float z = static_cast<float>(luaL_checknumber(state, 3));
    lua_pushvector(state, x, y, z);
    return 1;
}

int InstanceNew(lua_State *state)
{
    auto *runtime = static_cast<LuauRuntime *>(
        lua_tolightuserdata(state, lua_upvalueindex(1))
    );
    const int classNameIndex =
        lua_type(state, 1) == LUA_TUSERDATA ? 2 : 1;
    const char *className = luaL_checkstring(state, classNameIndex);
    if (std::string(className) == "Animation")
    {
        PushAnimationObject(
            state,
            runtime,
            ObjectKind::Animation,
            "Animation"
        );
        return 1;
    }
    SceneNode *node = CreateInstance(*runtime, className);
    if (node == nullptr)
    {
        luaL_error(state, "Instance.new does not support class '%s'", className);
        return 0;
    }
    PushObject(state, runtime, ObjectKind::Node, node);
    return 1;
}

void PushVector3(lua_State *state, Vector3 value)
{
    lua_pushvector(state, value.x, value.y, value.z);
}

bool ReadVector3(lua_State *state, int index, Vector3 &value)
{
    const float *components = lua_tovector(state, index);
    if (components == nullptr)
    {
        return false;
    }
    value = {components[0], components[1], components[2]};
    return std::isfinite(value.x) && std::isfinite(value.y) &&
        std::isfinite(value.z);
}

const char *ClassName(const SceneNode &node)
{
    switch (node.type)
    {
    case SceneNodeType::Scene:
    case SceneNodeType::Game:
        return "DataModel";
    case SceneNodeType::Workspace:
        return "Workspace";
    case SceneNodeType::Material:
        return "Material";
    case SceneNodeType::Part:
        return "Part";
    case SceneNodeType::Camera:
        return "Camera";
    case SceneNodeType::Animator:
        return "Animator";
    case SceneNodeType::Bone:
        return "Bone";
    }
    return "Instance";
}

int FindFirstChild(lua_State *state)
{
    LuaObject *object = CheckObject(state, 1);
    const char *name = luaL_checkstring(state, 2);
    SceneNode *child = FindChildByName(object->node, name);
    if (child == nullptr)
    {
        lua_pushnil(state);
    }
    else
    {
        PushObject(state, object->runtime, ObjectKind::Node, child);
    }
    return 1;
}

int GetChildren(lua_State *state)
{
    LuaObject *object = CheckObject(state, 1);
    lua_createtable(
        state,
        object->node != nullptr
            ? static_cast<int>(object->node->children.size())
            : 0,
        0
    );
    if (object->node != nullptr)
    {
        int index = 1;
        for (SceneNode &child : object->node->children)
        {
            PushObject(state, object->runtime, ObjectKind::Node, &child);
            lua_rawseti(state, -2, index++);
        }
    }
    return 1;
}

int IsA(lua_State *state)
{
    LuaObject *object = CheckObject(state, 1);
    const char *className = luaL_checkstring(state, 2);
    lua_pushboolean(
        state,
        object->node != nullptr &&
            (std::string(className) == "Instance" ||
             std::string(className) == ClassName(*object->node))
    );
    return 1;
}

int GetFullName(lua_State *state)
{
    LuaObject *object = CheckObject(state, 1);
    std::string fullName;
    for (SceneNode *node = object->node; node != nullptr; node = node->parent)
    {
        if (!fullName.empty())
        {
            fullName.insert(0, ".");
        }
        fullName.insert(0, node->name);
    }
    lua_pushlstring(state, fullName.data(), fullName.size());
    return 1;
}

int GetService(lua_State *state)
{
    LuaObject *object = CheckObject(state, 1);
    const char *serviceName = luaL_checkstring(state, 2);
    if (std::string(serviceName) == "Workspace")
    {
        PushObject(
            state,
            object->runtime,
            ObjectKind::Node,
            LuaRuntimeAccess::SceneFor(*object->runtime).Workspace()
        );
    }
    else if (std::string(serviceName) == "RunService")
    {
        PushObject(state, object->runtime, ObjectKind::RunService);
    }
    else if (std::string(serviceName) == "UserInputService")
    {
        PushObject(state, object->runtime, ObjectKind::Input);
    }
    else if (std::string(serviceName) == "Weapon")
    {
        PushObject(state, object->runtime, ObjectKind::Weapon);
    }
    else if (std::string(serviceName) == "ViewModel")
    {
        PushObject(state, object->runtime, ObjectKind::ViewModel);
    }
    else if (std::string(serviceName) == "Players")
    {
        PushObject(state, object->runtime, ObjectKind::Players);
    }
    else
    {
        luaL_error(state, "GetService does not support '%s'", serviceName);
        return 0;
    }
    return 1;
}

int ConnectHeartbeat(lua_State *state)
{
    LuaObject *signal = CheckObject(state, 1);
    luaL_checktype(state, 2, LUA_TFUNCTION);
    lua_pushvalue(state, 2);
    const int reference = lua_ref(state, -1);
    lua_pop(state, 1);
    LuaRuntimeAccess::AddHeartbeatCallback(*signal->runtime, reference);
    return 0;
}

int IsKeyDown(lua_State *state)
{
    const char *key = luaL_checkstring(state, 2);
    int raylibKey = 0;
    if (std::string(key) == "W") raylibKey = KEY_W;
    else if (std::string(key) == "A") raylibKey = KEY_A;
    else if (std::string(key) == "S") raylibKey = KEY_S;
    else if (std::string(key) == "D") raylibKey = KEY_D;
    else if (std::string(key) == "Q") raylibKey = KEY_Q;
    else if (std::string(key) == "E") raylibKey = KEY_E;
    else if (std::string(key) == "R") raylibKey = KEY_R;
    else if (std::string(key) == "Space") raylibKey = KEY_SPACE;
    lua_pushboolean(state, raylibKey != 0 && ::IsKeyDown(raylibKey));
    return 1;
}

int IsKeyPressed(lua_State *state)
{
    const char *key = luaL_checkstring(state, 2);
    int raylibKey = 0;
    if (std::string(key) == "W") raylibKey = KEY_W;
    else if (std::string(key) == "A") raylibKey = KEY_A;
    else if (std::string(key) == "S") raylibKey = KEY_S;
    else if (std::string(key) == "D") raylibKey = KEY_D;
    else if (std::string(key) == "Q") raylibKey = KEY_Q;
    else if (std::string(key) == "E") raylibKey = KEY_E;
    else if (std::string(key) == "R") raylibKey = KEY_R;
    else if (std::string(key) == "Space") raylibKey = KEY_SPACE;
    lua_pushboolean(state, raylibKey != 0 && ::IsKeyPressed(raylibKey));
    return 1;
}

int IsMouseButtonDownLua(lua_State *state)
{
    const char *button = luaL_checkstring(state, 2);
    lua_pushboolean(
        state,
        std::string(button) == "MouseButton1" &&
            IsMouseButtonDown(MOUSE_BUTTON_LEFT)
    );
    return 1;
}

int IsMouseButtonPressedLua(lua_State *state)
{
    const char *button = luaL_checkstring(state, 2);
    lua_pushboolean(
        state,
        std::string(button) == "MouseButton1" &&
            IsMouseButtonPressed(MOUSE_BUTTON_LEFT)
    );
    return 1;
}

int GetMouseDeltaLua(lua_State *state)
{
    const Vector2 delta = GetMouseDelta();
    lua_pushvector(state, delta.x, delta.y, 0.0f);
    return 1;
}

int AnimatorLoadAnimation(lua_State *state)
{
    LuaObject *animator = CheckObject(state, 1);
    LuaObject *animation = CheckObject(state, 2);
    if (animation->kind != ObjectKind::Animation)
    {
        luaL_error(state, "Animator:LoadAnimation expects an Animation instance");
        return 0;
    }
    ViewModel &viewModel = LuaRuntimeAccess::ViewModelFor(*animator->runtime);
    if (!viewModel.HasAnimation(animation->animationName))
    {
        luaL_error(
            state,
            "model has no animation named '%s'",
            animation->animationName
        );
        return 0;
    }
    PushAnimationObject(
        state,
        animator->runtime,
        ObjectKind::AnimationTrack,
        animation->animationName
    );
    return 1;
}

int AnimationTrackPlay(lua_State *state)
{
    LuaObject *track = CheckObject(state, 1);
    const bool played = LuaRuntimeAccess::ViewModelFor(*track->runtime)
        .PlayAnimation(track->animationName, track->looped);
    lua_pushboolean(state, played);
    return 1;
}

int AnimationTrackStop(lua_State *state)
{
    LuaObject *track = CheckObject(state, 1);
    LuaRuntimeAccess::ViewModelFor(*track->runtime)
        .StopAnimation(track->animationName);
    return 0;
}

bool ReadNumberArgument(lua_State *state, int index, float &value)
{
    value = static_cast<float>(luaL_checknumber(state, index));
    return std::isfinite(value);
}

int HumanoidMove(lua_State *state)
{
    LuaObject *object = CheckObject(state, 1);
    Vector3 direction{};
    if (object->player == nullptr || !ReadVector3(state, 2, direction))
    {
        luaL_error(state, "Humanoid:Move expects a Vector3");
        return 0;
    }
    const float length = std::hypot(direction.x, direction.z);
    if (length > 1.0f)
    {
        direction.x /= length;
        direction.z /= length;
    }
    object->player->moveDirection = {direction.x, 0.0f, direction.z};
    return 0;
}

int HumanoidGetState(lua_State *state)
{
    LuaObject *object = CheckObject(state, 1);
    const Player *player = object->player;
    const char *name = "Running";
    if (player != nullptr && !player->grounded)
    {
        name = player->velocity.y > 0.0f ? "Jumping" : "Freefall";
    }
    lua_pushstring(state, name);
    return 1;
}

int CharacterFindChild(lua_State *state)
{
    LuaObject *object = CheckObject(state, 1);
    const std::string name = luaL_checkstring(state, 2);
    if (name == "Humanoid")
    {
        PushPlayerObject(state, object->runtime, ObjectKind::Humanoid, object->player);
    }
    else if (name == "HumanoidRootPart")
    {
        PushPlayerObject(state, object->runtime, ObjectKind::RootPart, object->player);
    }
    else
    {
        lua_pushnil(state);
    }
    return 1;
}

int PlayersGetPlayers(lua_State *state)
{
    LuaObject *object = CheckObject(state, 1);
    Players &players = LuaRuntimeAccess::PlayersFor(*object->runtime);
    lua_createtable(state, static_cast<int>(players.All().size()), 0);
    int index = 1;
    for (Player &player : players.All())
    {
        PushPlayerObject(state, object->runtime, ObjectKind::Player, &player);
        lua_rawseti(state, -2, index++);
    }
    return 1;
}

bool PushPhysicsProperty(
    lua_State *state,
    LuaObject *object,
    const std::string &property
)
{
    Players &players = LuaRuntimeAccess::PlayersFor(*object->runtime);
    if (object->kind == ObjectKind::Game && property == "Players")
    {
        PushObject(state, object->runtime, ObjectKind::Players);
        return true;
    }
    if (object->kind == ObjectKind::Players)
    {
        if (property == "LocalPlayer")
        {
            if (players.LocalPlayer() == nullptr)
            {
                lua_pushnil(state);
            }
            else
            {
                PushPlayerObject(
                    state,
                    object->runtime,
                    ObjectKind::Player,
                    players.LocalPlayer()
                );
            }
            return true;
        }
        if (property == "NumPlayers")
        {
            lua_pushinteger(state, static_cast<int>(players.All().size()));
            return true;
        }
        if (property == "GetPlayers")
        {
            PushFunction(state, PlayersGetPlayers, "GetPlayers");
            return true;
        }
        if (property == "ClassName")
        {
            lua_pushstring(state, "Players");
            return true;
        }
        return false;
    }

    Player *player = object->player;
    if (player != nullptr)
    {
        if (object->kind == ObjectKind::Player)
        {
            if (property == "Name")
            {
                lua_pushstring(state, player->name.c_str());
            }
            else if (property == "UserId")
            {
                lua_pushinteger(state, player->userId);
            }
            else if (property == "ClassName")
            {
                lua_pushstring(state, "Player");
            }
            else if (property == "Character")
            {
                PushPlayerObject(
                    state,
                    object->runtime,
                    ObjectKind::Character,
                    player
                );
            }
            else
            {
                return false;
            }
            return true;
        }
        if (object->kind == ObjectKind::Character)
        {
            if (property == "Name")
            {
                lua_pushstring(state, player->name.c_str());
            }
            else if (property == "ClassName")
            {
                lua_pushstring(state, "Model");
            }
            else if (property == "Humanoid")
            {
                PushPlayerObject(
                    state,
                    object->runtime,
                    ObjectKind::Humanoid,
                    player
                );
            }
            else if (property == "HumanoidRootPart")
            {
                PushPlayerObject(
                    state,
                    object->runtime,
                    ObjectKind::RootPart,
                    player
                );
            }
            else if (property == "FindFirstChild" || property == "WaitForChild")
            {
                PushFunction(state, CharacterFindChild, "FindFirstChild");
            }
            else
            {
                return false;
            }
            return true;
        }
        if (object->kind == ObjectKind::Humanoid)
        {
            if (property == "WalkSpeed")
            {
                lua_pushnumber(state, player->walkSpeed);
            }
            else if (property == "JumpPower")
            {
                lua_pushnumber(state, player->jumpPower);
            }
            else if (property == "Jump")
            {
                lua_pushboolean(state, player->jumpRequested);
            }
            else if (property == "Health")
            {
                lua_pushnumber(state, player->health);
            }
            else if (property == "MaxHealth")
            {
                lua_pushnumber(state, player->maxHealth);
            }
            else if (property == "MoveDirection")
            {
                PushVector3(state, player->moveDirection);
            }
            else if (property == "ClassName")
            {
                lua_pushstring(state, "Humanoid");
            }
            else if (property == "Move")
            {
                PushFunction(state, HumanoidMove, "Move");
            }
            else if (property == "GetState")
            {
                PushFunction(state, HumanoidGetState, "GetState");
            }
            else
            {
                return false;
            }
            return true;
        }
        if (object->kind == ObjectKind::RootPart)
        {
            if (property == "Position")
            {
                PushVector3(state, player->position);
            }
            else if (property == "Velocity" || property == "AssemblyLinearVelocity")
            {
                PushVector3(state, player->velocity);
            }
            else if (property == "Size")
            {
                PushVector3(
                    state,
                    {
                        player->halfExtents.x * 2.0f,
                        player->halfExtents.y * 2.0f,
                        player->halfExtents.z * 2.0f
                    }
                );
            }
            else if (property == "Name")
            {
                lua_pushstring(state, "HumanoidRootPart");
            }
            else if (property == "ClassName")
            {
                lua_pushstring(state, "Part");
            }
            else
            {
                return false;
            }
            return true;
        }
    }

    SceneNode *node = object->node;
    if (object->kind == ObjectKind::Node && node != nullptr)
    {
        if (property == "Anchored")
        {
            lua_pushboolean(state, node->anchored);
        }
        else if (property == "CanCollide")
        {
            lua_pushboolean(state, node->canCollide);
        }
        else if (property == "Velocity" || property == "AssemblyLinearVelocity")
        {
            PushVector3(state, node->velocity);
        }
        else if (property == "Friction")
        {
            lua_pushnumber(state, node->friction);
        }
        else if (property == "Elasticity")
        {
            lua_pushnumber(state, node->elasticity);
        }
        else if (property == "Gravity" && node->type == SceneNodeType::Workspace)
        {
            lua_pushnumber(state, node->gravity);
        }
        else
        {
            return false;
        }
        return true;
    }
    return false;
}

bool AssignPhysicsProperty(
    lua_State *state,
    LuaObject *object,
    const std::string &property
)
{
    Player *player = object->player;
    if (player != nullptr && object->kind == ObjectKind::Humanoid)
    {
        float number = 0.0f;
        if (property == "WalkSpeed" &&
            ReadNumberArgument(state, 3, number) && number >= 0.0f)
        {
            player->walkSpeed = number;
        }
        else if (property == "JumpPower" &&
            ReadNumberArgument(state, 3, number) && number >= 0.0f)
        {
            player->jumpPower = number;
        }
        else if (property == "Jump")
        {
            luaL_checktype(state, 3, LUA_TBOOLEAN);
            player->jumpRequested = lua_toboolean(state, 3) != 0;
        }
        else if (property == "MaxHealth" &&
            ReadNumberArgument(state, 3, number) && number > 0.0f)
        {
            player->maxHealth = number;
            player->health = std::min(player->health, number);
        }
        else if (property == "Health" &&
            ReadNumberArgument(state, 3, number))
        {
            player->health = std::clamp(number, 0.0f, player->maxHealth);
        }
        else
        {
            return false;
        }
        return true;
    }
    if (player != nullptr && object->kind == ObjectKind::RootPart)
    {
        Vector3 value{};
        if (property == "Position" && ReadVector3(state, 3, value))
        {
            player->position = value;
        }
        else if (
            (property == "Velocity" || property == "AssemblyLinearVelocity") &&
            ReadVector3(state, 3, value)
        )
        {
            player->velocity = value;
        }
        else
        {
            return false;
        }
        return true;
    }

    SceneNode *node = object->node;
    if (object->kind != ObjectKind::Node || node == nullptr)
    {
        return false;
    }
    float number = 0.0f;
    Vector3 value{};
    if (property == "Anchored")
    {
        luaL_checktype(state, 3, LUA_TBOOLEAN);
        node->anchored = lua_toboolean(state, 3) != 0;
        if (node->anchored)
        {
            node->velocity = {};
        }
    }
    else if (property == "CanCollide")
    {
        luaL_checktype(state, 3, LUA_TBOOLEAN);
        node->canCollide = lua_toboolean(state, 3) != 0;
    }
    else if (
        (property == "Velocity" || property == "AssemblyLinearVelocity") &&
        ReadVector3(state, 3, value)
    )
    {
        node->velocity = value;
    }
    else if (
        property == "Friction" &&
        ReadNumberArgument(state, 3, number) && number >= 0.0f
    )
    {
        node->friction = number;
    }
    else if (property == "Elasticity" && ReadNumberArgument(state, 3, number))
    {
        node->elasticity = std::clamp(number, 0.0f, 1.0f);
    }
    else if (
        property == "Gravity" && node->type == SceneNodeType::Workspace &&
        ReadNumberArgument(state, 3, number) && number >= 0.0f
    )
    {
        node->gravity = number;
    }
    else
    {
        return false;
    }
    return true;
}

int ObjectIndex(lua_State *state)
{
    LuaObject *object = CheckObject(state, 1);
    const char *key = luaL_checkstring(state, 2);
    const std::string property(key);
    if (PushPhysicsProperty(state, object, property))
    {
        return 1;
    }
    if (object->kind == ObjectKind::Game)
    {
        if (property == "GetService")
        {
            PushFunction(state, GetService, "GetService");
            return 1;
        }
        if (property == "Name")
        {
            lua_pushstring(state, object->node != nullptr ? object->node->name.c_str() : "Game");
            return 1;
        }
        if (object->node != nullptr)
        {
            SceneNode *child = FindChildByName(object->node, key);
            if (child != nullptr)
            {
                PushObject(state, object->runtime, ObjectKind::Node, child);
                return 1;
            }
        }
    }
    else if (object->kind == ObjectKind::Node ||
             object->kind == ObjectKind::Script)
    {
        SceneNode *node = object->node;
        if (property == "Name")
        {
            lua_pushstring(
                state,
                object->kind == ObjectKind::Script
                    ? "Script"
                    : (node != nullptr ? node->name.c_str() : "")
            );
            return 1;
        }
        if (property == "ClassName")
        {
            lua_pushstring(
                state,
                object->kind == ObjectKind::Script
                    ? "Script"
                    : (node != nullptr ? ClassName(*node) : "Instance")
            );
            return 1;
        }
        if (property == "Parent")
        {
            SceneNode *parent = object->kind == ObjectKind::Script
                ? node
                : (node != nullptr ? node->parent : nullptr);
            if (parent == nullptr)
            {
                lua_pushnil(state);
            }
            else
            {
                PushObject(state, object->runtime, ObjectKind::Node, parent);
            }
            return 1;
        }
        if (property == "Position" && node != nullptr)
        {
            PushVector3(state, node->position);
            return 1;
        }
        if (property == "Target" && node != nullptr)
        {
            PushVector3(state, node->target);
            return 1;
        }
        if (property == "Size" && node != nullptr)
        {
            PushVector3(state, node->size);
            return 1;
        }
        if (property == "FieldOfView" && node != nullptr)
        {
            lua_pushnumber(state, node->fieldOfView);
            return 1;
        }
        if (property == "CurrentCamera" && node != nullptr &&
            node->type == SceneNodeType::Workspace)
        {
            PushObject(
                state,
                object->runtime,
                ObjectKind::Node,
                LuaRuntimeAccess::SceneFor(*object->runtime).Camera()
            );
            return 1;
        }
        if (property == "FindFirstChild")
        {
            PushFunction(state, FindFirstChild, "FindFirstChild");
            return 1;
        }
        if (property == "GetChildren")
        {
            PushFunction(state, GetChildren, "GetChildren");
            return 1;
        }
        if (property == "IsA")
        {
            PushFunction(state, IsA, "IsA");
            return 1;
        }
        if (property == "GetFullName")
        {
            PushFunction(state, GetFullName, "GetFullName");
            return 1;
        }
        if (node != nullptr)
        {
            SceneNode *child = FindChildByName(node, key);
            if (child != nullptr)
            {
                PushObject(state, object->runtime, ObjectKind::Node, child);
                return 1;
            }
        }
    }
    else if (object->kind == ObjectKind::RunService &&
             property == "Heartbeat")
    {
        PushObject(state, object->runtime, ObjectKind::Signal);
        return 1;
    }
    else if (object->kind == ObjectKind::Signal && property == "Connect")
    {
        PushFunction(state, ConnectHeartbeat, "Connect");
        return 1;
    }
    else if (object->kind == ObjectKind::Input)
    {
        if (property == "IsKeyDown")
        {
            PushFunction(state, IsKeyDown, "IsKeyDown");
            return 1;
        }
        if (property == "IsKeyPressed")
        {
            PushFunction(state, IsKeyPressed, "IsKeyPressed");
            return 1;
        }
        if (property == "IsMouseButtonDown")
        {
            PushFunction(state, IsMouseButtonDownLua, "IsMouseButtonDown");
            return 1;
        }
        if (property == "IsMouseButtonPressed")
        {
            PushFunction(state, IsMouseButtonPressedLua, "IsMouseButtonPressed");
            return 1;
        }
        if (property == "GetMouseDelta")
        {
            PushFunction(state, GetMouseDeltaLua, "GetMouseDelta");
            return 1;
        }
    }
    else if (object->kind == ObjectKind::Weapon)
    {
        if (property == "MagazineAmmo")
        {
            lua_pushinteger(state, object->runtime->GetMagazineAmmo());
            return 1;
        }
        if (property == "ReserveAmmo")
        {
            lua_pushinteger(state, object->runtime->GetReserveAmmo());
            return 1;
        }
        if (property == "HudVisible")
        {
            lua_pushboolean(state, object->runtime->IsHudVisible());
            return 1;
        }
        if (property == "ViewModelVisible")
        {
            lua_pushboolean(state, object->runtime->IsViewModelVisible());
            return 1;
        }
        if (property == "Animator")
        {
            PushObject(state, object->runtime, ObjectKind::Animator);
            return 1;
        }
    }
    else if (object->kind == ObjectKind::ViewModel)
    {
        if (property == "PositionOffset")
        {
            PushVector3(state, object->runtime->GetViewModelPositionOffset());
            return 1;
        }
        if (property == "RotationOffset")
        {
            PushVector3(state, object->runtime->GetViewModelRotationOffset());
            return 1;
        }
        if (property == "Visible")
        {
            lua_pushboolean(state, object->runtime->IsViewModelVisible());
            return 1;
        }
        if (property == "Camera")
        {
            PushObject(state, object->runtime, ObjectKind::ViewModelCamera);
            return 1;
        }
    }
    else if (object->kind == ObjectKind::ViewModelCamera)
    {
        const Camera3D &camera = LuaRuntimeAccess::ViewModelFor(*object->runtime).GetCamera();
        if (property == "ClassName")
        {
            lua_pushstring(state, "Camera");
            return 1;
        }
        if (property == "Position")
        {
            PushVector3(state, camera.position);
            return 1;
        }
        if (property == "Target")
        {
            PushVector3(state, camera.target);
            return 1;
        }
        if (property == "Up")
        {
            PushVector3(state, camera.up);
            return 1;
        }
        if (property == "FieldOfView")
        {
            lua_pushnumber(state, object->runtime->GetViewModelFieldOfView());
            return 1;
        }
    }
    else if (object->kind == ObjectKind::Animator)
    {
        if (property == "LoadAnimation")
        {
            PushFunction(state, AnimatorLoadAnimation, "LoadAnimation");
            return 1;
        }
    }
    else if (object->kind == ObjectKind::Animation)
    {
        if (property == "Name")
        {
            lua_pushstring(state, object->animationName);
            return 1;
        }
        if (property == "ClassName")
        {
            lua_pushstring(state, "Animation");
            return 1;
        }
    }
    else if (object->kind == ObjectKind::AnimationTrack)
    {
        if (property == "Name")
        {
            lua_pushstring(state, object->animationName);
            return 1;
        }
        if (property == "ClassName")
        {
            lua_pushstring(state, "AnimationTrack");
            return 1;
        }
        if (property == "Animation")
        {
            PushAnimationObject(
                state,
                object->runtime,
                ObjectKind::Animation,
                object->animationName
            );
            return 1;
        }
        if (property == "Looped")
        {
            lua_pushboolean(state, object->looped);
            return 1;
        }
        if (property == "IsPlaying")
        {
            lua_pushboolean(
                state,
                LuaRuntimeAccess::ViewModelFor(*object->runtime)
                    .IsAnimationPlaying(object->animationName)
            );
            return 1;
        }
        if (property == "Length")
        {
            lua_pushnumber(
                state,
                LuaRuntimeAccess::ViewModelFor(*object->runtime)
                    .GetAnimationLength(object->animationName)
            );
            return 1;
        }
        if (property == "Play")
        {
            PushFunction(state, AnimationTrackPlay, "Play");
            return 1;
        }
        if (property == "Stop")
        {
            PushFunction(state, AnimationTrackStop, "Stop");
            return 1;
        }
    }
    else if (object->kind == ObjectKind::InstanceFactory &&
             property == "new")
    {
        lua_pushlightuserdata(state, object->runtime);
        lua_pushcclosure(state, InstanceNew, "Instance.new", 1);
        return 1;
    }

    lua_pushnil(state);
    return 1;
}

int ObjectNewIndex(lua_State *state)
{
    LuaObject *object = CheckObject(state, 1);
    const char *key = luaL_checkstring(state, 2);
    const std::string property(key);
    if (AssignPhysicsProperty(state, object, property))
    {
        return 0;
    }
    if (object->kind == ObjectKind::Animation && property == "Name")
    {
        size_t length = 0;
        const char *name = luaL_checklstring(state, 3, &length);
        if (length >= sizeof(object->animationName))
        {
            luaL_error(state, "Animation.Name is too long");
            return 0;
        }
        std::memcpy(object->animationName, name, length);
        object->animationName[length] = '\0';
        return 0;
    }
    if (object->kind == ObjectKind::AnimationTrack && property == "Looped")
    {
        object->looped = lua_toboolean(state, 3) != 0;
        return 0;
    }
    if (object->kind == ObjectKind::Node && object->node != nullptr)
    {
        if (property == "Name")
        {
            object->node->name = luaL_checkstring(state, 3);
            return 0;
        }
        Vector3 value{};
        if (property == "Position" && ReadVector3(state, 3, value))
        {
            object->node->position = value;
            return 0;
        }
        if (property == "Target" && ReadVector3(state, 3, value))
        {
            object->node->target = value;
            return 0;
        }
        if (property == "Size" && ReadVector3(state, 3, value) &&
            value.x > 0.0f && value.y > 0.0f && value.z > 0.0f)
        {
            object->node->size = value;
            return 0;
        }
        if (property == "FieldOfView")
        {
            const float fov = static_cast<float>(luaL_checknumber(state, 3));
            if (!std::isfinite(fov) || fov <= 1.0f || fov >= 179.0f)
            {
                luaL_error(state, "FieldOfView must be between 1 and 179 degrees");
                return 0;
            }
            object->node->fieldOfView = fov;
            return 0;
        }
        if (property == "Parent")
        {
            if (lua_isnil(state, 3) && object->node->parent == nullptr)
            {
                return 0;
            }
            if (lua_isnil(state, 3))
            {
                luaL_error(state, "detaching instances is not supported");
                return 0;
            }
            LuaObject *parent = CheckObject(state, 3);
            if (parent->node == object->node->parent)
            {
                return 0;
            }
            SceneNode *workspace =
                LuaRuntimeAccess::SceneFor(*object->runtime).Workspace();
            if (parent->node != workspace || workspace == nullptr)
            {
                luaL_error(state, "instances can only be parented to Workspace");
                return 0;
            }
            workspace->children.emplace_back(std::move(*object->node));
            object->node = &workspace->children.back();
            object->node->parent = workspace;
            object->node->parentName = workspace->name;
            return 0;
        }
    }
    if (object->kind == ObjectKind::Weapon)
    {
        if (property == "MagazineAmmo")
        {
            object->runtime->SetMagazineAmmo(
                static_cast<int>(luaL_checkinteger(state, 3))
            );
            return 0;
        }
        if (property == "ReserveAmmo")
        {
            object->runtime->SetReserveAmmo(
                static_cast<int>(luaL_checkinteger(state, 3))
            );
            return 0;
        }
        if (property == "HudVisible")
        {
            object->runtime->SetHudVisible(lua_toboolean(state, 3) != 0);
            return 0;
        }
        if (property == "ViewModelVisible")
        {
            object->runtime->SetViewModelVisible(lua_toboolean(state, 3) != 0);
            return 0;
        }
    }
    if (object->kind == ObjectKind::ViewModel)
    {
        Vector3 value{};
        if (property == "PositionOffset" && ReadVector3(state, 3, value))
        {
            object->runtime->SetViewModelPositionOffset(value);
            return 0;
        }
        if (property == "RotationOffset" && ReadVector3(state, 3, value))
        {
            object->runtime->SetViewModelRotationOffset(value);
            return 0;
        }
        if (property == "Visible")
        {
            object->runtime->SetViewModelVisible(lua_toboolean(state, 3) != 0);
            return 0;
        }
    }
    if (object->kind == ObjectKind::ViewModelCamera && property == "FieldOfView")
    {
        object->runtime->SetViewModelFieldOfView(
            static_cast<float>(luaL_checknumber(state, 3))
        );
        return 0;
    }
    luaL_error(state, "cannot assign property '%s'", key);
    return 0;
}

int ObjectEqual(lua_State *state)
{
    LuaObject *left = CheckObject(state, 1);
    LuaObject *right = CheckObject(state, 2);
    const bool equal = left->kind == ObjectKind::Animation ||
            left->kind == ObjectKind::AnimationTrack
        ? lua_rawequal(state, 1, 2) != 0
        : left->runtime == right->runtime &&
              left->kind == right->kind &&
              left->node == right->node &&
              left->player == right->player;
    lua_pushboolean(state, equal);
    return 1;
}

void PushEnumGroup(lua_State *state, const char *name, const char *const *values, int count)
{
    lua_createtable(state, 0, count);
    for (int index = 0; index < count; ++index)
    {
        lua_pushstring(state, values[index]);
        lua_setfield(state, -2, values[index]);
    }
    lua_setfield(state, -2, name);
}

void RegisterBindings(lua_State *state, LuauRuntime &runtime)
{
    luaL_newmetatable(state, objectMetatable);
    PushFunction(state, ObjectIndex, "__index");
    lua_setfield(state, -2, "__index");
    PushFunction(state, ObjectNewIndex, "__newindex");
    lua_setfield(state, -2, "__newindex");
    PushFunction(state, ObjectEqual, "__eq");
    lua_setfield(state, -2, "__eq");
    lua_pop(state, 1);

    PushObject(state, &runtime, ObjectKind::Game, FindGame(LuaRuntimeAccess::SceneFor(runtime)));
    lua_setglobal(state, "game");
    PushObject(
        state,
        &runtime,
        ObjectKind::Node,
        LuaRuntimeAccess::SceneFor(runtime).Workspace()
    );
    lua_setglobal(state, "workspace");
    PushObject(state, &runtime, ObjectKind::Weapon);
    lua_setglobal(state, "weapon");

    lua_createtable(state, 0, 1);
    PushFunction(state, Vector3New, "Vector3.new");
    lua_setfield(state, -2, "new");
    lua_setglobal(state, "Vector3");

    PushObject(state, &runtime, ObjectKind::InstanceFactory);
    lua_setglobal(state, "Instance");

    lua_createtable(state, 0, 2);
    const char *const keys[] = {
        "W", "A", "S", "D", "Q", "E", "R", "Space"
    };
    const char *const mouseButtons[] = {"MouseButton1"};
    PushEnumGroup(state, "KeyCode", keys, 8);
    PushEnumGroup(state, "UserInputType", mouseButtons, 1);
    lua_setglobal(state, "Enum");
}
}

LuauRuntime::LuauRuntime(Scene &scene, ViewModel &viewModel, Players &players)
    : scene_(scene), viewModel_(viewModel), players_(players)
{
}

LuauRuntime::~LuauRuntime()
{
    Shutdown();
}

bool LuauRuntime::Initialize(std::string &error)
{
    Shutdown();
    state_ = luaL_newstate();
    if (state_ == nullptr)
    {
        error = "could not create Luau VM";
        return false;
    }

    luaL_openlibs(state_);
    lua_pushnil(state_);
    lua_setglobal(state_, "debug");
    RegisterBindings(state_, *this);
    luaL_sandbox(state_);
    lua_setreadonly(state_, LUA_GLOBALSINDEX, 0);
    error.clear();
    return true;
}

bool LuauRuntime::RunScript(
    const std::string &path,
    SceneNode *parent,
    std::string &error
)
{
    if (state_ == nullptr)
    {
        error = "Luau VM is not initialized";
        return false;
    }

    const std::filesystem::path scriptPath(path);
    const std::filesystem::path normalizedPath = scriptPath.lexically_normal();
    bool hasParentTraversal = false;
    for (const std::filesystem::path &component : scriptPath)
    {
        hasParentTraversal = hasParentTraversal || component == "..";
    }
    const std::string normalizedName = normalizedPath.generic_string();
    if (scriptPath.is_absolute() || !scriptPath.root_name().empty() ||
        hasParentTraversal ||
        normalizedName.rfind("src/lua/", 0) != 0 ||
        normalizedPath.extension() != ".luau")
    {
        error = "Luau scripts must be .luau files inside 'src/lua': '" + path + "'";
        return false;
    }

    std::ifstream sourceFile(normalizedPath, std::ios::binary);
    if (!sourceFile)
    {
        error = "could not open Luau script '" + path + "'";
        return false;
    }
    const std::string source(
        (std::istreambuf_iterator<char>(sourceFile)),
        std::istreambuf_iterator<char>()
    );
    if (sourceFile.bad())
    {
        error = "failed while reading Luau script '" + path + "'";
        return false;
    }

    size_t bytecodeSize = 0;
    char *bytecode = luau_compile(source.data(), source.size(), nullptr, &bytecodeSize);
    if (bytecode == nullptr)
    {
        error = "Luau compiler returned no bytecode for '" + path + "'";
        return false;
    }
    const int loadStatus = luau_load(
        state_,
        path.c_str(),
        bytecode,
        bytecodeSize,
        0
    );
    std::free(bytecode);
    if (loadStatus != LUA_OK)
    {
        const char *message = lua_tostring(state_, -1);
        error = "failed to load Luau script '" + path + "': " +
            (message != nullptr ? message : "unknown VM error");
        lua_pop(state_, 1);
        return false;
    }

    PushObject(state_, this, ObjectKind::Script, parent);
    lua_setglobal(state_, "script");
    if (lua_pcall(state_, 0, 0, 0) != LUA_OK)
    {
        const char *message = lua_tostring(state_, -1);
        error = "error in Luau script '" + path + "': " +
            (message != nullptr ? message : "unknown runtime error");
        lua_pop(state_, 1);
        lua_pushnil(state_);
        lua_setglobal(state_, "script");
        return false;
    }
    lua_pushnil(state_);
    lua_setglobal(state_, "script");
    error.clear();
    return true;
}

bool LuauRuntime::RunAttachedScripts(std::string &error)
{
    return RunAttachedScripts(*scene_.Root(), error);
}

bool LuauRuntime::RunAttachedScripts(SceneNode &node, std::string &error)
{
    for (const std::string &path : node.scriptPaths)
    {
        if (!RunScript(path, &node, error))
        {
            return false;
        }
    }
    for (SceneNode &child : node.children)
    {
        if (!RunAttachedScripts(child, error))
        {
            return false;
        }
    }
    return true;
}

void LuauRuntime::Update(float deltaTime)
{
    if (state_ == nullptr || !std::isfinite(deltaTime) || deltaTime < 0.0f)
    {
        return;
    }

    const std::size_t callbackCount = heartbeatCallbacks_.size();
    for (std::size_t index = 0; index < callbackCount; ++index)
    {
        const int reference = heartbeatCallbacks_[index];
        if (reference == LUA_NOREF)
        {
            continue;
        }
        lua_getref(state_, reference);
        lua_pushnumber(state_, deltaTime);
        if (lua_pcall(state_, 1, 0, 0) != LUA_OK)
        {
            const char *message = lua_tostring(state_, -1);
            TraceLog(
                LOG_ERROR,
                "Luau Heartbeat callback failed: %s",
                message != nullptr ? message : "unknown runtime error"
            );
            lua_pop(state_, 1);
            lua_unref(state_, reference);
            heartbeatCallbacks_[index] = LUA_NOREF;
        }
    }
    heartbeatCallbacks_.erase(
        std::remove(
            heartbeatCallbacks_.begin(),
            heartbeatCallbacks_.end(),
            LUA_NOREF
        ),
        heartbeatCallbacks_.end()
    );
}

void LuauRuntime::Shutdown()
{
    if (state_ != nullptr)
    {
        for (const int reference : heartbeatCallbacks_)
        {
            if (reference != LUA_NOREF)
            {
                lua_unref(state_, reference);
            }
        }
        lua_close(state_);
        state_ = nullptr;
    }
    heartbeatCallbacks_.clear();
}

void LuauRuntime::AddHeartbeatCallback(int reference)
{
    heartbeatCallbacks_.push_back(reference);
}

int LuauRuntime::GetMagazineAmmo() const
{
    return magazineAmmo_;
}

int LuauRuntime::GetReserveAmmo() const
{
    return reserveAmmo_;
}

bool LuauRuntime::IsHudVisible() const
{
    return hudVisible_;
}

bool LuauRuntime::IsViewModelVisible() const
{
    return viewModelVisible_;
}

Vector3 LuauRuntime::GetViewModelPositionOffset() const
{
    return viewModelPositionOffset_;
}

Vector3 LuauRuntime::GetViewModelRotationOffset() const
{
    return viewModelRotationOffset_;
}

float LuauRuntime::GetViewModelFieldOfView() const
{
    return viewModelFieldOfView_;
}

void LuauRuntime::SetMagazineAmmo(int value)
{
    magazineAmmo_ = std::max(0, value);
}

void LuauRuntime::SetReserveAmmo(int value)
{
    reserveAmmo_ = std::max(0, value);
}

void LuauRuntime::SetHudVisible(bool visible)
{
    hudVisible_ = visible;
}

void LuauRuntime::SetViewModelVisible(bool visible)
{
    viewModelVisible_ = visible;
}

void LuauRuntime::SetViewModelPositionOffset(Vector3 value)
{
    viewModelPositionOffset_ = value;
}

void LuauRuntime::SetViewModelRotationOffset(Vector3 value)
{
    viewModelRotationOffset_ = value;
}

void LuauRuntime::SetViewModelFieldOfView(float value)
{
    if (std::isfinite(value) && value > 1.0f && value < 179.0f)
    {
        viewModelFieldOfView_ = value;
    }
}

SceneNode *LuauRuntime::CreateDetachedPart()
{
    auto instance = std::make_unique<SceneNode>();
    instance->type = SceneNodeType::Part;
    instance->name = "Part";
    instance->position = {0.0f, 0.0f, 0.0f};
    instance->size = {4.0f, 1.0f, 2.0f};
    SceneNode *result = instance.get();
    detachedInstances_.push_back(std::move(instance));
    return result;
}
}
