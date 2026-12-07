#pragma once

#include <string>
#include <vector>

namespace ge
{
class Arguments
{
public:
    Arguments();
    Arguments(int argc, char **argv);

    void Parse(int argc, char **argv);
    bool Has(const char *name) const;
    bool HasHelp() const;
    void PrintHelp() const;
    int GetInt(const char *name, int defaultValue) const;
    const std::vector<std::string> &Unknown() const;

    int ScreenWidth() const;
    int ScreenHeight() const;
    int TargetFps() const;

private:
    struct Option
    {
        std::string name;
        std::string value;
    };

    std::vector<Option> options_;
    std::vector<std::string> unknown_;
};
}
