#include "Scene.h"

#include <cctype>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <utility>
#include <vector>

namespace
{
struct Token
{
    std::string text;
    std::size_t line = 0;
};

bool IsPunctuation(char value)
{
    return value == '{' || value == '}' || value == '=' ||
        value == ';' || value == ',';
}

bool Tokenize(std::istream &input, std::vector<Token> &tokens)
{
    std::string line;
    std::size_t lineNumber = 0;
    while (std::getline(input, line))
    {
        ++lineNumber;
        for (std::size_t index = 0; index < line.size();)
        {
            const unsigned char value = static_cast<unsigned char>(line[index]);
            if (std::isspace(value))
            {
                ++index;
                continue;
            }
            if (line[index] == '#')
            {
                break;
            }
            if (IsPunctuation(line[index]))
            {
                tokens.push_back({line.substr(index, 1), lineNumber});
                ++index;
                continue;
            }

            const std::size_t start = index;
            while (index < line.size() &&
                !std::isspace(static_cast<unsigned char>(line[index])) &&
                !IsPunctuation(line[index]) &&
                line[index] != '#')
            {
                ++index;
            }
            tokens.push_back({line.substr(start, index - start), lineNumber});
            if (index < line.size() && line[index] == '#')
            {
                break;
            }
        }
    }

    return !input.bad();
}

bool IsFinite(Vector3 value)
{
    return std::isfinite(value.x) &&
        std::isfinite(value.y) &&
        std::isfinite(value.z);
}

bool IsUnitColor(Vector3 value)
{
    return IsFinite(value) &&
        value.x >= 0.0f && value.x <= 1.0f &&
        value.y >= 0.0f && value.y <= 1.0f &&
        value.z >= 0.0f && value.z <= 1.0f;
}

bool AreParallel(Vector3 first, Vector3 second)
{
    const Vector3 cross = {
        first.y * second.z - first.z * second.y,
        first.z * second.x - first.x * second.z,
        first.x * second.y - first.y * second.x
    };
    return cross.x * cross.x + cross.y * cross.y + cross.z * cross.z <= 1.0e-12f;
}

bool IsZero(Vector3 value)
{
    return value.x == 0.0f && value.y == 0.0f && value.z == 0.0f;
}

void SetError(std::string &error, std::size_t lineNumber, const std::string &reason)
{
    std::ostringstream message;
    message << "line " << lineNumber << ": " << reason;
    error = message.str();
}

class MapParser
{
public:
    MapParser(const std::vector<Token> &tokens, std::string &error)
        : tokens_(tokens), error_(error)
    {
    }

    bool Parse(ge::SceneNode &root)
    {
        root.type = ge::SceneNodeType::Scene;
        root.name = "Scene";

        if (!Expect("game"))
        {
            return false;
        }

        std::string gameName;
        if (!ReadName(gameName) || !Expect("{") || !Expect("workspace"))
        {
            return false;
        }

        ge::SceneNode game;
        game.type = ge::SceneNodeType::Game;
        game.name = gameName;

        ge::SceneNode workspace;
        workspace.type = ge::SceneNodeType::Workspace;
        if (!ReadName(workspace.name) || !Expect("{") ||
            !ParseWorkspace(workspace) || !Expect("}") || !Expect(";"))
        {
            return false;
        }
        while (At("script"))
        {
            ++index_;
            if (!ParseScript(game))
            {
                return false;
            }
        }
        if (!Expect("}") || !Expect(";"))
        {
            return false;
        }

        if (!AtEnd())
        {
            return Fail("unexpected entries after the game block");
        }

        if (!hasCamera_)
        {
            return Fail("workspace must define one camera");
        }

        for (ge::SceneNode &node : workspace.children)
        {
            if (node.type != ge::SceneNodeType::Part)
            {
                continue;
            }

            const auto material = materials_.find(node.materialName);
            if (material == materials_.end())
            {
                return Fail("part references an unknown material '" + node.materialName + "'");
            }
            node.material = material->second;
        }

        game.children.push_back(std::move(workspace));
        root.children.push_back(std::move(game));
        return true;
    }

private:
    bool ParseWorkspace(ge::SceneNode &workspace)
    {
        bool hasParent = false;
        bool hasGravity = false;
        while (!At("}") && !AtEnd())
        {
            std::string directive;
            if (!ReadName(directive))
            {
                return false;
            }

            if (directive == "gravity" && !hasGravity)
            {
                hasGravity = ReadScalar(workspace.gravity);
                if (!hasGravity)
                {
                    return false;
                }
                if (workspace.gravity < 0.0f)
                {
                    return Fail("gravity must not be negative");
                }
            }
            else if (directive == "parent" && !hasParent)
            {
                hasParent = Expect("=") &&
                    ReadName(workspace.parentName) && Expect(";");
                if (!hasParent)
                {
                    return false;
                }
            }
            else if (directive == "script")
            {
                if (!ParseScript(workspace))
                {
                    return false;
                }
            }
            else if (directive == "material")
            {
                std::string name;
                ge::Material material;
                ge::SceneNode materialNode;
                materialNode.type = ge::SceneNodeType::Material;
                if (!ParseMaterial(name, material, materialNode))
                {
                    return false;
                }
                if (!materials_.emplace(name, material).second)
                {
                    return Fail("duplicate material '" + name + "'");
                }
                materialNode.name = name;
                materialNode.material = material;
                workspace.children.push_back(std::move(materialNode));
            }
            else if (directive == "part")
            {
                ge::SceneNode part;
                if (!ParsePart(part))
                {
                    return false;
                }
                workspace.children.push_back(std::move(part));
            }
            else if (directive == "camera")
            {
                ge::SceneNode camera;
                if (hasCamera_ || !ParseCamera(camera))
                {
                    if (hasCamera_)
                    {
                        return Fail("workspace must define only one camera");
                    }
                    return false;
                }
                hasCamera_ = true;
                workspace.children.push_back(std::move(camera));
            }
            else
            {
                return Fail("unknown workspace entry '" + directive + "'");
            }
        }

        if (AtEnd())
        {
            return Fail("unterminated workspace block");
        }
        return hasParent || Fail("workspace must define a parent");
    }

    bool ParseMaterial(
        std::string &name,
        ge::Material &material,
        ge::SceneNode &materialNode
    )
    {
        if (!ReadName(name) || !Expect("{"))
        {
            return false;
        }

        bool hasParent = false;
        bool hasType = false;
        bool hasColor = false;
        std::string typeName;
        Vector3 color{};
        while (!At("}") && !AtEnd())
        {
            std::string property;
            if (!ReadName(property))
            {
                return false;
            }

            if (property == "parent" && !hasParent)
            {
                hasParent = Expect("=") &&
                    ReadName(materialNode.parentName) && Expect(";");
                if (!hasParent)
                {
                    return false;
                }
            }
            else if (property == "script")
            {
                if (!ParseScript(materialNode))
                {
                    return false;
                }
            }
            else if (property == "type" && !hasType)
            {
                hasType = Expect("=") && ReadName(typeName) && Expect(";");
                if (!hasType)
                {
                    return false;
                }
            }
            else if (property == "color" && !hasColor)
            {
                hasColor = ReadVector(color);
                if (!hasColor)
                {
                    return false;
                }
            }
            else
            {
                return Fail("unknown or duplicate material property '" + property + "'");
            }
        }

        if (!hasParent || !hasType || !hasColor || !IsUnitColor(color))
        {
            return Fail("material requires a parent, supported type, and RGB color in range");
        }

        material.diffuse = color;
        if (typeName == "Plastic")
        {
            material.type = ge::MaterialType::Plastic;
            material.ambient = {color.x * 0.15f, color.y * 0.15f, color.z * 0.15f};
            material.specular = {0.25f, 0.25f, 0.25f};
            material.shininess = 16.0f;
            material.environmentStrength = 0.0f;
        }
        else if (typeName == "SmoothPlastic")
        {
            material.type = ge::MaterialType::SmoothPlastic;
            material.ambient = {color.x * 0.15f, color.y * 0.15f, color.z * 0.15f};
            material.specular = {0.9f, 0.9f, 0.9f};
            material.shininess = 40.0f;
            material.environmentStrength = 0.12f;
        }
        else if (typeName == "Metal")
        {
            material.type = ge::MaterialType::Metal;
            material.ambient = {color.x * 0.08f, color.y * 0.08f, color.z * 0.08f};
            material.diffuse = {color.x * 0.75f, color.y * 0.75f, color.z * 0.75f};
            material.specular = {1.0f, 1.0f, 1.0f};
            material.shininess = 8.0f;
            material.environmentStrength = 2.0f;
        }
        else
        {
            return Fail("material type must be Plastic, SmoothPlastic, or Metal");
        }

        return Expect("}") && Expect(";");
    }

    bool ParsePart(ge::SceneNode &part)
    {
        part.type = ge::SceneNodeType::Part;
        if (!ReadName(part.name) || !Expect("{"))
        {
            return false;
        }

        bool hasPosition = false;
        bool hasSize = false;
        bool hasMesh = false;
        bool hasMaterial = false;
        bool hasParent = false;
        bool hasAnimator = false;
        bool hasAnchored = false;
        bool hasCanCollide = false;
        bool hasFriction = false;
        bool hasElasticity = false;
        while (!At("}") && !AtEnd())
        {
            std::string property;
            if (!ReadName(property))
            {
                return false;
            }

            if (property == "anchored" && !hasAnchored)
            {
                hasAnchored = ReadBool(part.anchored);
                if (!hasAnchored)
                {
                    return false;
                }
            }
            else if (property == "cancollide" && !hasCanCollide)
            {
                hasCanCollide = ReadBool(part.canCollide);
                if (!hasCanCollide)
                {
                    return false;
                }
            }
            else if (property == "friction" && !hasFriction)
            {
                hasFriction = ReadScalar(part.friction);
                if (!hasFriction || part.friction < 0.0f)
                {
                    return hasFriction
                        ? Fail("friction must not be negative")
                        : false;
                }
            }
            else if (property == "elasticity" && !hasElasticity)
            {
                hasElasticity = ReadScalar(part.elasticity);
                if (!hasElasticity || part.elasticity < 0.0f ||
                    part.elasticity > 1.0f)
                {
                    return hasElasticity
                        ? Fail("elasticity must be in [0, 1]")
                        : false;
                }
            }
            else if (property == "parent" && !hasParent)
            {
                hasParent = Expect("=") &&
                    ReadName(part.parentName) && Expect(";");
                if (!hasParent)
                {
                    return false;
                }
            }
            else if (property == "script")
            {
                if (!ParseScript(part))
                {
                    return false;
                }
            }
            else if (property == "position" && !hasPosition)
            {
                hasPosition = ReadVector(part.position);
                if (!hasPosition)
                {
                    return false;
                }
            }
            else if (property == "size" && !hasSize)
            {
                hasSize = ReadVector(part.size);
                if (!hasSize)
                {
                    return false;
                }
            }
            else if (property == "mesh" && !hasMesh)
            {
                hasMesh = Expect("=") && ReadName(part.meshPath) && Expect(";");
                if (!hasMesh)
                {
                    return false;
                }
            }
            else if (property == "material" && !hasMaterial)
            {
                hasMaterial = Expect("=") && ReadName(part.materialName) && Expect(";");
                if (!hasMaterial)
                {
                    return false;
                }
            }
            else if (property == "animator" && !hasAnimator)
            {
                ge::SceneNode animator;
                animator.type = ge::SceneNodeType::Animator;
                if (!ParseAnimator(animator))
                {
                    return false;
                }
                part.children.push_back(std::move(animator));
                hasAnimator = true;
            }
            else
            {
                return Fail("unknown or duplicate part property '" + property + "'");
            }
        }

        if (!hasParent || !hasPosition || !hasSize || !hasMaterial ||
            !IsFinite(part.position) || !IsFinite(part.size) ||
            part.size.x <= 0.0f || part.size.y <= 0.0f || part.size.z <= 0.0f)
        {
            return Fail("part requires a parent, finite position, positive size, and material");
        }

        return Expect("}") && Expect(";");
    }

    bool ParseAnimator(ge::SceneNode &animator)
    {
        if (!ReadName(animator.name) || !Expect("{"))
        {
            return false;
        }

        bool hasParent = false;
        while (!At("}") && !AtEnd())
        {
            std::string property;
            if (!ReadName(property))
            {
                return false;
            }

            if (property == "parent" && !hasParent)
            {
                hasParent = Expect("=") &&
                    ReadName(animator.parentName) && Expect(";");
                if (!hasParent)
                {
                    return false;
                }
            }
            else if (property == "script")
            {
                if (!ParseScript(animator))
                {
                    return false;
                }
            }
            else if (property == "animation")
            {
                std::string animationName;
                if (!Expect("=") || !ReadName(animationName) || !Expect(";"))
                {
                    return false;
                }
                animator.animationSequence.push_back(std::move(animationName));
            }
            else
            {
                return Fail("unknown or duplicate animator property '" + property + "'");
            }
        }

        if (!hasParent || animator.animationSequence.empty())
        {
            return Fail("animator requires a parent and at least one animation");
        }
        return Expect("}") && Expect(";");
    }

    bool ParseCamera(ge::SceneNode &camera)
    {
        camera.type = ge::SceneNodeType::Camera;
        if (!ReadName(camera.name) || !Expect("{"))
        {
            return false;
        }

        bool hasPosition = false;
        bool hasTarget = false;
        bool hasUp = false;
        bool hasFov = false;
        bool hasParent = false;
        while (!At("}") && !AtEnd())
        {
            std::string property;
            if (!ReadName(property))
            {
                return false;
            }

            if (property == "parent" && !hasParent)
            {
                hasParent = Expect("=") &&
                    ReadName(camera.parentName) && Expect(";");
                if (!hasParent)
                {
                    return false;
                }
            }
            else if (property == "script")
            {
                if (!ParseScript(camera))
                {
                    return false;
                }
            }
            else if (property == "position" && !hasPosition)
            {
                hasPosition = ReadVector(camera.position);
                if (!hasPosition)
                {
                    return false;
                }
            }
            else if (property == "target" && !hasTarget)
            {
                hasTarget = ReadVector(camera.target);
                if (!hasTarget)
                {
                    return false;
                }
            }
            else if (property == "up" && !hasUp)
            {
                hasUp = ReadVector(camera.up);
                if (!hasUp)
                {
                    return false;
                }
            }
            else if (property == "fov" && !hasFov)
            {
                hasFov = ReadScalar(camera.fieldOfView);
                if (!hasFov)
                {
                    return false;
                }
            }
            else
            {
                return Fail("unknown or duplicate camera property '" + property + "'");
            }
        }

        if (!hasParent || !hasPosition || !hasTarget || !hasUp || !hasFov ||
            !IsFinite(camera.position) || !IsFinite(camera.target) ||
            !IsFinite(camera.up) || IsZero(camera.up) ||
            (camera.position.x == camera.target.x &&
                camera.position.y == camera.target.y &&
                camera.position.z == camera.target.z) ||
            AreParallel(
                {
                    camera.target.x - camera.position.x,
                    camera.target.y - camera.position.y,
                    camera.target.z - camera.position.z
                },
                camera.up) ||
            !std::isfinite(camera.fieldOfView) ||
            camera.fieldOfView <= 1.0f || camera.fieldOfView >= 179.0f)
        {
            return Fail("camera parent or settings are missing or out of range");
        }

        return Expect("}") && Expect(";");
    }

    bool ParseScript(ge::SceneNode &node)
    {
        std::string path;
        if (!Expect("=") || !ReadName(path) || !Expect(";"))
        {
            return false;
        }
        node.scriptPaths.push_back(std::move(path));
        return true;
    }

    bool ReadVector(Vector3 &value)
    {
        if (!Expect("=") || !Expect("{") ||
            !ReadNumber(value.x) || !Expect(",") ||
            !ReadNumber(value.y) || !Expect(",") ||
            !ReadNumber(value.z) || !Expect("}") || !Expect(";"))
        {
            return false;
        }

        if (!IsFinite(value))
        {
            return Fail("vector components must be finite");
        }
        return true;
    }

    bool ReadScalar(float &value)
    {
        return Expect("=") && ReadNumber(value) && Expect(";");
    }

    bool ReadBool(bool &value)
    {
        std::string text;
        if (!Expect("=") || !ReadName(text))
        {
            return false;
        }
        if (text != "true" && text != "false")
        {
            return Fail("expected true or false");
        }
        value = text == "true";
        return Expect(";");
    }

    bool ReadNumber(float &value)
    {
        if (AtEnd())
        {
            return Fail("expected a numeric value");
        }

        char *end = nullptr;
        value = std::strtof(tokens_[index_].text.c_str(), &end);
        if (end == tokens_[index_].text.c_str() || *end != '\0')
        {
            return Fail("expected a numeric value");
        }

        ++index_;
        if (!std::isfinite(value))
        {
            return Fail("numeric values must be finite");
        }
        return true;
    }

    bool ReadName(std::string &name)
    {
        if (AtEnd() ||
            (tokens_[index_].text.size() == 1 &&
                IsPunctuation(tokens_[index_].text[0])))
        {
            return Fail("expected a name");
        }

        name = tokens_[index_++].text;
        return true;
    }

    bool Expect(const char *text)
    {
        if (!At(text))
        {
            return Fail(std::string("expected '") + text + "'");
        }
        ++index_;
        return true;
    }

    bool At(const char *text) const
    {
        return !AtEnd() && tokens_[index_].text == text;
    }

    bool AtEnd() const
    {
        return index_ >= tokens_.size();
    }

    bool Fail(const std::string &reason)
    {
        const std::size_t line = AtEnd()
            ? (tokens_.empty() ? 1 : tokens_.back().line + 1)
            : tokens_[index_].line;
        SetError(error_, line, reason);
        return false;
    }

    const std::vector<Token> &tokens_;
    std::string &error_;
    std::size_t index_ = 0;
    bool hasCamera_ = false;
    std::unordered_map<std::string, ge::Material> materials_;
};

const ge::SceneNode *FindChild(const ge::SceneNode &parent, ge::SceneNodeType type)
{
    for (const ge::SceneNode &child : parent.children)
    {
        if (child.type == type)
        {
            return &child;
        }
    }
    return nullptr;
}

bool SetParentLinks(
    ge::SceneNode &node,
    ge::SceneNode *parent,
    std::string &error
)
{
    if (node.type == ge::SceneNodeType::Game)
    {
        if (!node.parentName.empty())
        {
            error = "game must not define a parent";
            return false;
        }
        node.parent = nullptr;
    }
    else if (node.type != ge::SceneNodeType::Scene)
    {
        if (parent == nullptr || node.parentName != parent->name)
        {
            error = "instance '" + node.name + "' must name its containing parent '" +
                (parent != nullptr ? parent->name : std::string()) + "'";
            return false;
        }
        node.parent = parent;
    }

    for (ge::SceneNode &child : node.children)
    {
        if (!SetParentLinks(child, &node, error))
        {
            return false;
        }
    }
    return true;
}
}

namespace ge
{
Scene::Scene()
{
    root_.type = SceneNodeType::Scene;
    root_.name = "Scene";
}

bool Scene::LoadMap(const std::string &path, std::string &error)
{
    std::ifstream mapFile(path);
    if (!mapFile)
    {
        error = "could not open map file '" + path + "'";
        return false;
    }

    std::vector<Token> tokens;
    if (!Tokenize(mapFile, tokens))
    {
        error = "failed while reading map file '" + path + "'";
        return false;
    }

    SceneNode newRoot;
    MapParser parser(tokens, error);
    if (!parser.Parse(newRoot))
    {
        return false;
    }

    if (!SetParentLinks(newRoot, nullptr, error))
    {
        return false;
    }

    root_ = std::move(newRoot);
    error.clear();
    return true;
}

SceneNode *Scene::Root()
{
    return &root_;
}

const SceneNode *Scene::Root() const
{
    return &root_;
}

SceneNode *Scene::Workspace()
{
    SceneNode *game = nullptr;
    for (SceneNode &child : root_.children)
    {
        if (child.type == SceneNodeType::Game)
        {
            game = &child;
            break;
        }
    }
    if (game == nullptr)
    {
        return nullptr;
    }
    for (SceneNode &child : game->children)
    {
        if (child.type == SceneNodeType::Workspace)
        {
            return &child;
        }
    }
    return nullptr;
}

const SceneNode *Scene::Workspace() const
{
    const SceneNode *game = FindChild(root_, SceneNodeType::Game);
    return game != nullptr ? FindChild(*game, SceneNodeType::Workspace) : nullptr;
}

SceneNode *Scene::Camera()
{
    SceneNode *workspace = Workspace();
    if (workspace == nullptr)
    {
        return nullptr;
    }
    for (SceneNode &child : workspace->children)
    {
        if (child.type == SceneNodeType::Camera)
        {
            return &child;
        }
    }
    return nullptr;
}

const SceneNode *Scene::Camera() const
{
    const SceneNode *workspace = Workspace();
    return workspace != nullptr ? FindChild(*workspace, SceneNodeType::Camera) : nullptr;
}
}
