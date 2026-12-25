#pragma once
#include <nlohmann/json.hpp>

namespace workbench {
using Json = nlohmann::ordered_json;   // keeps the order of schema properties, so forms look as the schema was written
}
