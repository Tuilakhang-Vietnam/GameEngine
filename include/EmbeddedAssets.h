#pragma once

#include <string>

namespace ge
{
// Extracts the resources packed into the executable and switches the process
// working directory to their temporary runtime directory.
bool PrepareEmbeddedAssets(std::string &error);
}
