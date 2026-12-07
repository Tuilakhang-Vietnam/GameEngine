#include "Arguments.h"

#include <cstdlib>
#include <cstring>
#include <iostream>

namespace ge
{
Arguments::Arguments()
{
}

Arguments::Arguments(int argc, char **argv)
{
    Parse(argc, argv);
}

void Arguments::Parse(int argc, char **argv)
{
    options_.clear();
    unknown_.clear();

    for (int i = 1; i < argc; ++i)
    {
        const char *argument = argv[i];
        if (argument[0] != '-')
        {
            unknown_.push_back(argument);
            continue;
        }

        const char *separator = std::strchr(argument, '=');
        if (separator != nullptr)
        {
            const std::string name(argument, separator);
            options_.push_back({name, separator + 1});
            continue;
        }

        if (i + 1 < argc && argv[i + 1][0] != '-')
        {
            options_.push_back({argument, argv[i + 1]});
            ++i;
        }
        else
        {
            options_.push_back({argument, ""});
        }
    }
}

bool Arguments::Has(const char *name) const
{
    for (const Option &option : options_)
    {
        if (option.name == name)
        {
            return true;
        }
    }
    return false;
}

bool Arguments::HasHelp() const
{
    return Has("--help") || Has("-h");
}

void Arguments::PrintHelp() const
{
    std::cout
        << "Launch options:\n"
        << "  --width <pixels>\n"
        << "  --height <pixels>\n"
        << "  --fps <frames>\n"
        << "  -h, --help\n";
}

int Arguments::GetInt(const char *name, int defaultValue) const
{
    for (const Option &option : options_)
    {
        if (option.name == name)
        {
            char *end = nullptr;
            const long parsed = std::strtol(option.value.c_str(), &end, 10);
            if (end != option.value.c_str() &&
                *end == '\0' &&
                parsed > 0)
            {
                return static_cast<int>(parsed);
            }
        }
    }

    return defaultValue;
}

const std::vector<std::string> &Arguments::Unknown() const
{
    return unknown_;
}

int Arguments::ScreenWidth() const
{
    return GetInt("--width", 960);
}

int Arguments::ScreenHeight() const
{
    return GetInt("--height", 540);
}

int Arguments::TargetFps() const
{
    return GetInt("--fps", 60);
}
}
