#pragma once
#include <filesystem>
#include <string>

#include "util/Paths.h"
#include "util/Text.h"

// Carpeta temporal que se borra al salir del scope.
struct TempDir {
  std::filesystem::path path;
  TempDir() {
    path = std::filesystem::temp_directory_path() / ("cm_test_" + dw::text::randomHex(10));
    std::filesystem::create_directories(path);
  }
  ~TempDir() {
    std::error_code ec;
    std::filesystem::remove_all(path, ec);
  }
};
