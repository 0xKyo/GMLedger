#pragma once
#include <nlohmann/json.hpp>

namespace dw {
// Siempre ordered_json: respeta el orden de inserción (diffs estables y preserva claves desconocidas).
using Json = nlohmann::ordered_json;
}  // namespace dw
