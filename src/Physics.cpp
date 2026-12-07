#include "Physics.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace ge
{
namespace
{
constexpr float epsilon = 1.0e-4f;
constexpr float maxSubstep = 1.0f / 120.0f;
constexpr int maxSubsteps = 12;
constexpr float maxFrameTime = 0.1f;
constexpr float terminalSpeed = 120.0f;
constexpr float stepHeight = 0.5f;
constexpr float groundAcceleration = 90.0f;
constexpr float airAcceleration = 35.0f;
constexpr float bounceThreshold = 1.5f;
constexpr float voidHeight = -100.0f;
constexpr float frozenHeight = -500.0f;
constexpr float density = 10.0f;
constexpr float playerMass = 70.0f;
constexpr float cellSize = 4.0f;
constexpr double maxBoxCells = 64.0;
constexpr double maxQueryCells = 1024.0;

float &Component(Vector3 &value, int axis)
{
    return axis == 0 ? value.x : (axis == 1 ? value.y : value.z);
}

float Component(const Vector3 &value, int axis)
{
    return axis == 0 ? value.x : (axis == 1 ? value.y : value.z);
}

Box BoxFrom(const Vector3 &center, const Vector3 &half)
{
    return {
        {center.x - half.x, center.y - half.y, center.z - half.z},
        {center.x + half.x, center.y + half.y, center.z + half.z}
    };
}

Box BoxOfNode(const SceneNode &node)
{
    return BoxFrom(
        node.position,
        {node.size.x * 0.5f, node.size.y * 0.5f, node.size.z * 0.5f}
    );
}

Vector3 CenterOf(const Box &box)
{
    return {
        (box.min.x + box.max.x) * 0.5f,
        (box.min.y + box.max.y) * 0.5f,
        (box.min.z + box.max.z) * 0.5f
    };
}

float Penetration(const Box &first, const Box &second, int axis)
{
    return std::min(Component(first.max, axis), Component(second.max, axis)) -
        std::max(Component(first.min, axis), Component(second.min, axis));
}

float ExitDistance(const Box &box, const Box &other, int axis)
{
    const float forward = Component(other.max, axis) - Component(box.min, axis);
    const float backward = Component(box.max, axis) - Component(other.min, axis);
    return forward < backward ? forward : -backward;
}

int ShallowestExit(const Box &box, const Box &other, float &distance)
{
    int bestAxis = 0;
    distance = ExitDistance(box, other, 0);
    for (int axis = 1; axis < 3; ++axis)
    {
        const float candidate = ExitDistance(box, other, axis);
        if (std::fabs(candidate) < std::fabs(distance))
        {
            bestAxis = axis;
            distance = candidate;
        }
    }
    return bestAxis;
}

bool SameBox(const Box &first, const Box &second)
{
    return first.min.x == second.min.x && first.min.y == second.min.y &&
        first.min.z == second.min.z && first.max.x == second.max.x &&
        first.max.y == second.max.y && first.max.z == second.max.z;
}

float Mass(const SceneNode &node)
{
    return std::max(node.size.x * node.size.y * node.size.z * density, 0.01f);
}

int CellOf(float value)
{
    return static_cast<int>(std::floor(std::clamp(value / cellSize, -1.0e6f, 1.0e6f)));
}

std::int64_t CellKey(int x, int y, int z)
{
    return (static_cast<std::int64_t>(x & 0x1FFFFF) << 42) |
        (static_cast<std::int64_t>(y & 0x1FFFFF) << 21) |
        static_cast<std::int64_t>(z & 0x1FFFFF);
}

double CellCount(int minX, int minY, int minZ, int maxX, int maxY, int maxZ)
{
    return static_cast<double>(maxX - minX + 1) *
        static_cast<double>(maxY - minY + 1) *
        static_cast<double>(maxZ - minZ + 1);
}

void ImpartPush(SceneNode &part, int axis, float playerVelocity, float direction)
{
    float &velocity = Component(part.velocity, axis);
    const bool pushing = direction > 0.0f
        ? playerVelocity > velocity
        : playerVelocity < velocity;
    if (!pushing)
    {
        return;
    }
    const float share = playerMass / (playerMass + Mass(part));
    velocity += (playerVelocity - velocity) * share;
}
}

void Physics::StaticGrid::Clear()
{
    cells_.clear();
    large_.clear();
    all_.clear();
}

void Physics::StaticGrid::Insert(int id, const Box &box)
{
    if (static_cast<std::size_t>(id) >= stamps_.size())
    {
        stamps_.resize(static_cast<std::size_t>(id) + 1, 0);
    }
    all_.push_back(id);

    const int minX = CellOf(box.min.x);
    const int minY = CellOf(box.min.y);
    const int minZ = CellOf(box.min.z);
    const int maxX = CellOf(box.max.x);
    const int maxY = CellOf(box.max.y);
    const int maxZ = CellOf(box.max.z);
    if (CellCount(minX, minY, minZ, maxX, maxY, maxZ) > maxBoxCells)
    {
        large_.push_back(id);
        return;
    }
    for (int x = minX; x <= maxX; ++x)
    {
        for (int y = minY; y <= maxY; ++y)
        {
            for (int z = minZ; z <= maxZ; ++z)
            {
                cells_[CellKey(x, y, z)].push_back(id);
            }
        }
    }
}

void Physics::StaticGrid::Query(const Box &box, std::vector<int> &result)
{
    result.clear();
    if (all_.empty())
    {
        return;
    }

    const int minX = CellOf(box.min.x);
    const int minY = CellOf(box.min.y);
    const int minZ = CellOf(box.min.z);
    const int maxX = CellOf(box.max.x);
    const int maxY = CellOf(box.max.y);
    const int maxZ = CellOf(box.max.z);
    if (CellCount(minX, minY, minZ, maxX, maxY, maxZ) > maxQueryCells)
    {
        result = all_;
        return;
    }

    if (++stamp_ == 0)
    {
        std::fill(stamps_.begin(), stamps_.end(), 0u);
        stamp_ = 1;
    }
    for (const int id : large_)
    {
        stamps_[static_cast<std::size_t>(id)] = stamp_;
        result.push_back(id);
    }
    for (int x = minX; x <= maxX; ++x)
    {
        for (int y = minY; y <= maxY; ++y)
        {
            for (int z = minZ; z <= maxZ; ++z)
            {
                const auto cell = cells_.find(CellKey(x, y, z));
                if (cell == cells_.end())
                {
                    continue;
                }
                for (const int id : cell->second)
                {
                    unsigned &stamp = stamps_[static_cast<std::size_t>(id)];
                    if (stamp != stamp_)
                    {
                        stamp = stamp_;
                        result.push_back(id);
                    }
                }
            }
        }
    }
}

Physics::Physics(Scene &scene, Players &players)
    : scene_(scene), players_(players)
{
}

void Physics::Step(float deltaTime)
{
    SceneNode *workspace = scene_.Workspace();
    if (workspace == nullptr || !std::isfinite(deltaTime) || deltaTime <= 0.0f)
    {
        return;
    }

    deltaTime = std::min(deltaTime, maxFrameTime);
    const int steps = std::clamp(
        static_cast<int>(std::ceil(deltaTime / maxSubstep)),
        1,
        maxSubsteps
    );
    const float h = deltaTime / static_cast<float>(steps);
    const float gravity = workspace->gravity;

    Sync();
    for (int step = 0; step < steps; ++step)
    {
        for (Player &player : players_.All())
        {
            StepPlayer(player, h, gravity);
        }
        StepDynamics(h, gravity);
    }
    for (Player &player : players_.All())
    {
        player.jumpRequested = false;
    }
}

void Physics::Sync()
{
    SceneNode *workspace = scene_.Workspace();
    pendingStaticNodes_.clear();
    pendingStaticBoxes_.clear();
    dynamics_.clear();
    for (SceneNode &child : workspace->children)
    {
        if (child.type != SceneNodeType::Part)
        {
            continue;
        }
        if (!child.anchored)
        {
            dynamics_.push_back(&child);
        }
        else if (child.canCollide)
        {
            pendingStaticNodes_.push_back(&child);
            pendingStaticBoxes_.push_back(BoxOfNode(child));
        }
    }

    bool changed = pendingStaticNodes_.size() != staticNodes_.size();
    for (std::size_t index = 0; !changed && index < staticNodes_.size(); ++index)
    {
        changed = pendingStaticNodes_[index] != staticNodes_[index] ||
            !SameBox(pendingStaticBoxes_[index], staticBoxes_[index]);
    }
    if (!changed)
    {
        return;
    }

    staticNodes_.swap(pendingStaticNodes_);
    staticBoxes_.swap(pendingStaticBoxes_);
    staticGrid_.Clear();
    for (std::size_t index = 0; index < staticBoxes_.size(); ++index)
    {
        staticGrid_.Insert(static_cast<int>(index), staticBoxes_[index]);
    }
}

float Physics::MoveAxis(
    Box &box,
    int axis,
    float delta,
    bool includeDynamics,
    SceneNode *&hitNode
)
{
    hitNode = nullptr;
    if (delta == 0.0f)
    {
        return 0.0f;
    }

    Box swept = box;
    if (delta > 0.0f)
    {
        Component(swept.max, axis) += delta;
    }
    else
    {
        Component(swept.min, axis) += delta;
    }

    const int first = (axis + 1) % 3;
    const int second = (axis + 2) % 3;
    float result = delta;
    const auto consider = [&](const Box &other, SceneNode *node)
    {
        if (Penetration(box, other, first) <= epsilon ||
            Penetration(box, other, second) <= epsilon)
        {
            return;
        }
        if (delta > 0.0f)
        {
            const float gap = Component(other.min, axis) - Component(box.max, axis);
            if (gap >= -epsilon && gap < result)
            {
                result = std::max(gap, 0.0f);
                hitNode = node;
            }
        }
        else
        {
            const float gap = Component(other.max, axis) - Component(box.min, axis);
            if (gap <= epsilon && gap > result)
            {
                result = std::min(gap, 0.0f);
                hitNode = node;
            }
        }
    };

    staticGrid_.Query(swept, candidates_);
    for (const int id : candidates_)
    {
        const std::size_t index = static_cast<std::size_t>(id);
        consider(staticBoxes_[index], staticNodes_[index]);
    }
    if (includeDynamics)
    {
        for (SceneNode *node : dynamics_)
        {
            if (!node->canCollide)
            {
                continue;
            }
            const Box other = BoxOfNode(*node);
            if (Penetration(swept, other, axis) > 0.0f)
            {
                consider(other, node);
            }
        }
    }

    Component(box.min, axis) += result;
    Component(box.max, axis) += result;
    return result;
}

Vector3 Physics::Depenetrate(Box &box, bool includeDynamics)
{
    Vector3 total{};
    for (int iteration = 0; iteration < 4; ++iteration)
    {
        float bestDepth = epsilon;
        int bestAxis = -1;
        float bestPush = 0.0f;
        const auto consider = [&](const Box &other)
        {
            for (int axis = 0; axis < 3; ++axis)
            {
                if (Penetration(box, other, axis) <= epsilon)
                {
                    return;
                }
            }
            float distance = 0.0f;
            const int axis = ShallowestExit(box, other, distance);
            if (std::fabs(distance) > bestDepth)
            {
                bestDepth = std::fabs(distance);
                bestAxis = axis;
                bestPush = distance;
            }
        };

        staticGrid_.Query(box, candidates_);
        for (const int id : candidates_)
        {
            consider(staticBoxes_[static_cast<std::size_t>(id)]);
        }
        if (includeDynamics)
        {
            for (SceneNode *node : dynamics_)
            {
                if (node->canCollide)
                {
                    consider(BoxOfNode(*node));
                }
            }
        }
        if (bestAxis < 0)
        {
            break;
        }
        Component(box.min, bestAxis) += bestPush;
        Component(box.max, bestAxis) += bestPush;
        Component(total, bestAxis) += bestPush;
    }
    return total;
}

void Physics::StepPlayer(Player &player, float h, float gravity)
{
    if (player.health <= 0.0f || player.position.y < voidHeight)
    {
        players_.Respawn(player);
    }

    Vector3 &velocity = player.velocity;
    float directionX = player.moveDirection.x;
    float directionZ = player.moveDirection.z;
    const float directionLength = std::hypot(directionX, directionZ);
    if (directionLength > 1.0f)
    {
        directionX /= directionLength;
        directionZ /= directionLength;
    }
    const float targetX = directionX * player.walkSpeed;
    const float targetZ = directionZ * player.walkSpeed;
    const float acceleration =
        (player.grounded ? groundAcceleration : airAcceleration) * h;
    const float differenceX = targetX - velocity.x;
    const float differenceZ = targetZ - velocity.z;
    const float difference = std::hypot(differenceX, differenceZ);
    if (difference <= acceleration)
    {
        velocity.x = targetX;
        velocity.z = targetZ;
    }
    else
    {
        velocity.x += differenceX / difference * acceleration;
        velocity.z += differenceZ / difference * acceleration;
    }

    velocity.y = std::max(velocity.y - gravity * h, -terminalSpeed);
    if (player.jumpRequested && player.grounded)
    {
        velocity.y = player.jumpPower;
        player.grounded = false;
    }

    Box box = BoxFrom(player.position, player.halfExtents);
    MoveHorizontal(box, 0, velocity.x * h, player);
    MoveHorizontal(box, 2, velocity.z * h, player);

    SceneNode *hit = nullptr;
    const float deltaY = velocity.y * h;
    MoveAxis(box, 1, deltaY, true, hit);
    if (hit != nullptr)
    {
        player.grounded = deltaY < 0.0f;
        velocity.y = 0.0f;
    }
    else
    {
        player.grounded = false;
    }

    const Vector3 push = Depenetrate(box, false);
    if ((push.y > 0.0f && velocity.y < 0.0f) ||
        (push.y < 0.0f && velocity.y > 0.0f))
    {
        velocity.y = 0.0f;
    }
    if (push.y > 0.0f)
    {
        player.grounded = true;
    }
    player.position = CenterOf(box);
}

void Physics::MoveHorizontal(Box &box, int axis, float delta, Player &player)
{
    if (delta == 0.0f)
    {
        return;
    }

    const Box start = box;
    SceneNode *hit = nullptr;
    MoveAxis(box, axis, delta, true, hit);
    if (hit == nullptr)
    {
        return;
    }

    if (player.grounded)
    {
        Box raised = start;
        SceneNode *blocker = nullptr;
        const float lifted = MoveAxis(raised, 1, stepHeight, true, blocker);
        if (lifted > epsilon)
        {
            const float advanced = MoveAxis(raised, axis, delta, true, blocker);
            const float progressed =
                std::fabs(Component(box.min, axis) - Component(start.min, axis));
            if (std::fabs(advanced) > progressed + epsilon)
            {
                MoveAxis(raised, 1, -lifted, true, blocker);
                box = raised;
                return;
            }
        }
    }

    float &velocity = Component(player.velocity, axis);
    if (hit->anchored)
    {
        velocity = 0.0f;
    }
    else
    {
        ImpartPush(*hit, axis, velocity, delta);
    }
}

void Physics::StepDynamics(float h, float gravity)
{
    for (SceneNode *node : dynamics_)
    {
        IntegrateDynamic(*node, h, gravity);
    }

    collidables_.clear();
    for (SceneNode *node : dynamics_)
    {
        if (node->canCollide)
        {
            collidables_.push_back(node);
        }
    }
    if (collidables_.empty())
    {
        return;
    }

    const int iterations = collidables_.size() > 1 ? 3 : 1;
    for (int iteration = 0; iteration < iterations; ++iteration)
    {
        ResolvePairs();
        ResolveAgainstPlayers();
        ResolveAgainstStatics();
    }
}

void Physics::IntegrateDynamic(SceneNode &node, float h, float gravity)
{
    Vector3 &velocity = node.velocity;
    velocity.y = std::max(velocity.y - gravity * h, -terminalSpeed);

    if (node.position.y < frozenHeight)
    {
        node.anchored = true;
        node.canCollide = false;
        node.velocity = {};
        return;
    }
    if (!node.canCollide)
    {
        node.position.x += velocity.x * h;
        node.position.y += velocity.y * h;
        node.position.z += velocity.z * h;
        return;
    }

    Box box = BoxOfNode(node);
    bool grounded = false;
    SceneNode *ground = nullptr;
    const int order[3] = {1, 0, 2};
    for (const int axis : order)
    {
        const float delta = Component(velocity, axis) * h;
        SceneNode *hit = nullptr;
        MoveAxis(box, axis, delta, false, hit);
        if (hit == nullptr)
        {
            continue;
        }
        float &speed = Component(velocity, axis);
        const float bounce = std::max(node.elasticity, hit->elasticity);
        speed = std::fabs(speed) > bounceThreshold ? -speed * bounce : 0.0f;
        if (axis == 1 && delta < 0.0f)
        {
            grounded = true;
            ground = hit;
        }
    }

    if (grounded)
    {
        const float mu = std::sqrt(node.friction * ground->friction);
        const float drop = mu * gravity * h;
        const float speed = std::hypot(velocity.x, velocity.z);
        if (speed <= drop)
        {
            velocity.x = 0.0f;
            velocity.z = 0.0f;
        }
        else
        {
            const float scale = (speed - drop) / speed;
            velocity.x *= scale;
            velocity.z *= scale;
        }
    }
    node.position = CenterOf(box);
}

void Physics::ResolvePairs()
{
    const int count = static_cast<int>(collidables_.size());
    if (count < 2)
    {
        return;
    }

    if (static_cast<int>(order_.size()) != count)
    {
        order_.resize(static_cast<std::size_t>(count));
        std::iota(order_.begin(), order_.end(), 0);
    }
    sweepBoxes_.resize(static_cast<std::size_t>(count));
    for (int index = 0; index < count; ++index)
    {
        sweepBoxes_[static_cast<std::size_t>(index)] =
            BoxOfNode(*collidables_[static_cast<std::size_t>(index)]);
    }

    for (int index = 1; index < count; ++index)
    {
        const int key = order_[static_cast<std::size_t>(index)];
        const float value = sweepBoxes_[static_cast<std::size_t>(key)].min.x;
        int slot = index - 1;
        while (slot >= 0 &&
            sweepBoxes_[static_cast<std::size_t>(order_[static_cast<std::size_t>(slot)])].min.x > value)
        {
            order_[static_cast<std::size_t>(slot + 1)] = order_[static_cast<std::size_t>(slot)];
            --slot;
        }
        order_[static_cast<std::size_t>(slot + 1)] = key;
    }

    for (int first = 0; first < count; ++first)
    {
        const int firstIndex = order_[static_cast<std::size_t>(first)];
        const float limit = sweepBoxes_[static_cast<std::size_t>(firstIndex)].max.x;
        for (int second = first + 1; second < count; ++second)
        {
            const int secondIndex = order_[static_cast<std::size_t>(second)];
            if (sweepBoxes_[static_cast<std::size_t>(secondIndex)].min.x > limit)
            {
                break;
            }
            ResolvePair(
                *collidables_[static_cast<std::size_t>(firstIndex)],
                *collidables_[static_cast<std::size_t>(secondIndex)]
            );
        }
    }
}

void Physics::ResolvePair(SceneNode &first, SceneNode &second)
{
    const Box a = BoxOfNode(first);
    const Box b = BoxOfNode(second);
    for (int axis = 0; axis < 3; ++axis)
    {
        if (Penetration(a, b, axis) <= epsilon)
        {
            return;
        }
    }

    float distance = 0.0f;
    const int axis = ShallowestExit(a, b, distance);
    const float sign = distance > 0.0f ? 1.0f : -1.0f;
    const float depth = std::fabs(distance);
    const float inverseFirst = 1.0f / Mass(first);
    const float inverseSecond = 1.0f / Mass(second);
    const float total = inverseFirst + inverseSecond;
    Component(first.position, axis) += sign * depth * (inverseFirst / total);
    Component(second.position, axis) -= sign * depth * (inverseSecond / total);

    float &firstSpeed = Component(first.velocity, axis);
    float &secondSpeed = Component(second.velocity, axis);
    const float closing = (firstSpeed - secondSpeed) * sign;
    if (closing < 0.0f)
    {
        const float bounce = closing < -bounceThreshold
            ? std::max(first.elasticity, second.elasticity)
            : 0.0f;
        const float impulse = -(1.0f + bounce) * closing / total;
        firstSpeed += impulse * inverseFirst * sign;
        secondSpeed -= impulse * inverseSecond * sign;
    }
}

void Physics::ResolveAgainstPlayers()
{
    for (Player &player : players_.All())
    {
        const Box playerBox = BoxFrom(player.position, player.halfExtents);
        for (SceneNode *node : collidables_)
        {
            const Box box = BoxOfNode(*node);
            bool overlapping = true;
            for (int axis = 0; axis < 3 && overlapping; ++axis)
            {
                overlapping = Penetration(box, playerBox, axis) > epsilon;
            }
            if (!overlapping)
            {
                continue;
            }

            float distance = 0.0f;
            const int axis = ShallowestExit(box, playerBox, distance);
            const float sign = distance > 0.0f ? 1.0f : -1.0f;
            Component(node->position, axis) += distance;
            float &speed = Component(node->velocity, axis);
            const float playerSpeed = Component(player.velocity, axis);
            if ((speed - playerSpeed) * sign < 0.0f)
            {
                speed = playerSpeed;
            }
        }
    }
}

void Physics::ResolveAgainstStatics()
{
    for (SceneNode *node : collidables_)
    {
        Box box = BoxOfNode(*node);
        const Vector3 push = Depenetrate(box, false);
        for (int axis = 0; axis < 3; ++axis)
        {
            const float amount = Component(push, axis);
            if (amount == 0.0f)
            {
                continue;
            }
            Component(node->position, axis) += amount;
            float &speed = Component(node->velocity, axis);
            if ((amount > 0.0f && speed < 0.0f) || (amount < 0.0f && speed > 0.0f))
            {
                speed = 0.0f;
            }
        }
    }
}
}