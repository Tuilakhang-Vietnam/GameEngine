#pragma once

#include "raylib.h"

namespace ge
{
class Shader
{
public:
    Shader();
    Shader(const char *vertexFile, const char *fragmentFile);
    Shader(const char *vertexCode, const char *fragmentCode, bool fromMemory);
    ~Shader();

    Shader(const Shader &) = delete;
    Shader &operator=(const Shader &) = delete;

    bool Load(const char *vertexFile, const char *fragmentFile);
    bool LoadFromMemory(const char *vertexCode, const char *fragmentCode);
    bool IsValid() const;
    void Unload();

    int GetLocation(const char *uniformName) const;
    void SetValue(int location, const void *value, int uniformType) const;
    ::Shader &GetRaylibShader();

private:
    ::Shader shader_;
};
}