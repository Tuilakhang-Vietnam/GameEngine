#pragma once

#include "Players.h"
#include "Scene.h"

#include "raylib.h"

#include <cstdint>
#include <unordered_map>
#include <vector>

namespace ge
{
struct Box
{
    Vector3 min;
    Vector3 max;
};

class Physics
{
public:
    Physics(Scene &scene, Players &players);

    Physics(const Physics &) = delete;
    Physics &operator=(const Physics &) = delete;

    void Step(float deltaTime);

private:
    class StaticGrid
    {
    public:
        void Clear();
        void Insert(int id, const Box &box);
        void Query(const Box &box, std::vector<int> &result);

    private:
        std::unordered_map<std::int64_t, std::vector<int>> cells_;
        std::vector<int> large_;
        std::vector<int> all_;
        std::vector<unsigned> stamps_;
        unsigned stamp_ = 0;
    };

    void Sync();
    void StepPlayer(Player &player, float h, float gravity);
    void MoveHorizontal(Box &box, int axis, float delta, Player &player);
    void StepDynamics(float h, float gravity);
    void IntegrateDynamic(SceneNode &node, float h, float gravity);
    void ResolvePairs();
    void ResolvePair(SceneNode &first, SceneNode &second);
    void ResolveAgainstPlayers();
    void ResolveAgainstStatics();
    float MoveAxis(
        Box &box,
        int axis,
        float delta,
        bool includeDynamics,
        SceneNode *&hitNode
    );
    Vector3 Depenetrate(Box &box, bool includeDynamics);

    Scene &scene_;
    Players &players_;
    StaticGrid staticGrid_;
    std::vector<SceneNode *> staticNodes_;
    std::vector<Box> staticBoxes_;
    std::vector<SceneNode *> pendingStaticNodes_;
    std::vector<Box> pendingStaticBoxes_;
    std::vector<SceneNode *> dynamics_;
    std::vector<SceneNode *> collidables_;
    std::vector<Box> sweepBoxes_;
    std::vector<int> order_;
    std::vector<int> candidates_;
};
}