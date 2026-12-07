#include "Players.h"

namespace ge
{
Player *Players::AddPlayer(const std::string &name)
{
    Player &player = players_.emplace_back();
    player.name = name;
    player.userId = nextUserId_++;
    player.position = spawn_;
    if (local_ == nullptr)
    {
        local_ = &player;
        player.local = true;
    }
    return &player;
}

Player *Players::LocalPlayer()
{
    return local_;
}

const Player *Players::LocalPlayer() const
{
    return local_;
}

std::deque<Player> &Players::All()
{
    return players_;
}

const std::deque<Player> &Players::All() const
{
    return players_;
}

void Players::SetSpawn(Vector3 position)
{
    spawn_ = position;
}

Vector3 Players::Spawn() const
{
    return spawn_;
}

void Players::Respawn(Player &player) const
{
    player.position = spawn_;
    player.velocity = {};
    player.moveDirection = {};
    player.health = player.maxHealth;
    player.grounded = false;
}
}