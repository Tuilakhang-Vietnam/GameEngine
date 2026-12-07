#include "Shader.h"

#include "rlgl.h"

namespace ge
{
Shader::Shader()
    : shader_{0, {0}}
{
}

Shader::Shader(const char *vertexFile, const char *fragmentFile)
    : shader_{0, {0}}
{
    Load(vertexFile, fragmentFile);
}

Shader::Shader(const char *vertexCode, const char *fragmentCode, bool fromMemory)
    : shader_{0, {0}}
{
    if (fromMemory)
    {
        LoadFromMemory(vertexCode, fragmentCode);
    }
}

Shader::~Shader()
{
    Unload();
}

bool Shader::Load(const char *vertexFile, const char *fragmentFile)
{
    Unload();
    shader_ = ::LoadShader(vertexFile, fragmentFile);
    if (!IsValid())
    {
        shader_ = {0, {0}};
        return false;
    }
    return true;
}

bool Shader::LoadFromMemory(const char *vertexCode, const char *fragmentCode)
{
    Unload();
    shader_ = ::LoadShaderFromMemory(vertexCode, fragmentCode);
    if (!IsValid())
    {
        shader_ = {0, {0}};
        return false;
    }
    return true;
}

bool Shader::IsValid() const
{
    return shader_.id != 0 && shader_.id != rlGetShaderIdDefault();
}

void Shader::Unload()
{
    if (IsValid())
    {
        ::UnloadShader(shader_);
    }
    shader_ = {0, {0}};
}

int Shader::GetLocation(const char *uniformName) const
{
    return IsValid() ? ::GetShaderLocation(shader_, uniformName) : -1;
}

void Shader::SetValue(int location, const void *value, int uniformType) const
{
    if (IsValid() && location >= 0)
    {
        ::SetShaderValue(shader_, location, value, uniformType);
    }
}

::Shader &Shader::GetRaylibShader()
{
    return shader_;
}
}