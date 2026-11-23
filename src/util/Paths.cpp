#include "util/Paths.h"

#include <SDL3/SDL.h>

namespace dw::paths {

std::filesystem::path fromUtf8(std::string_view utf8) {
  const std::u8string u8(reinterpret_cast<const char8_t*>(utf8.data()), utf8.size());
  return std::filesystem::path(u8);
}

std::string toUtf8(const std::filesystem::path& path) {
  const std::u8string u8 = path.u8string();
  return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

std::string toGenericUtf8(const std::filesystem::path& path) {
  const std::u8string u8 = path.generic_u8string();
  return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

namespace {
std::filesystem::path g_userDataOverride;
}

void setUserDataDirOverride(const std::filesystem::path& dir) { g_userDataOverride = dir; }

std::filesystem::path userDataDir() {
  if (!g_userDataOverride.empty()) {
    std::error_code ec;
    std::filesystem::create_directories(g_userDataOverride, ec);
    return g_userDataOverride;
  }
  char* raw = SDL_GetPrefPath("GMLedger", "gml");
  if (!raw) return std::filesystem::current_path();
  std::filesystem::path result = fromUtf8(raw);
  SDL_free(raw);
  return result;
}

}  // namespace dw::paths
