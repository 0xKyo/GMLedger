#pragma once
#include <filesystem>
#include <string>
#include <vector>

#include "map/Dungeon.h"

namespace dw {

struct DungeonImage {
  int w = 0, h = 0;
  std::vector<unsigned char> rgba;
};

// Carpeta de tiles de mazmorra: «<raíz del proyecto>/../Tiles/Dungeon».
std::filesystem::path dungeonTilesDir(const std::filesystem::path& projectRoot);

// Dibuja el plano con los PNG de `tilesDir` (64×64): suelos teñidos según el tema, muros con sus esquinas, puertas y objetos.
// false (con `error`) si falta la carpeta o un tile imprescindible.
bool renderDungeon(const DungeonPlan& plan, const DungeonSpec& spec, const std::filesystem::path& tilesDir, DungeonImage& out, std::string& error);
bool writeDungeonPng(const std::filesystem::path& path, const DungeonImage& img);

}  // namespace dw
