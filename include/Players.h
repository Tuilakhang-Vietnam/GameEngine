#pragma once

#include "raylib.h"

#include <deque>
#include <string>

namespace ge
{
struct Player
{
    std::string name;
    int userId = 0;
    bool local = false;
    Vector3 position{};
    Vector3 velocity{};
    Vector3 halfExtents{0.3f, 0.9f, 0.3f};
    Vector3 moveDirection{};
    float walkSpeed = 6.0f;
    float jumpPower = 8.0f;
    float health = 100.0f;
    float maxHealth = 100.0f;
    bool jumpRequested = false;
    bool grounded = false;
};

class Players
{
public:
    Player *AddPlayer(const std::string &name);
    Player *LocalPlayer();
    const Player *LocalPlayer() const;
    std::deque<Player> &All();
    const std::deque<Player> &All() const;
    void SetSpawn(Vector3 position);
    Vector3 Spawn() const;
    void Respawn(Player &player) const;

private:
    std::deque<Player> players_;
    Player *local_ = nullptr;
    Vector3 spawn_{0.0f, 2.0f, 0.0f};
    int nextUserId_ = 1;
};
}