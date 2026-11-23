#include "ui/DungeonRender.h"

#include <stb_image.h>
#include <stb_image_write.h>

#include <algorithm>
#include <fstream>
#include <map>

namespace dw {

namespace fs = std::filesystem;

namespace {

constexpr int T = kDungeonCellPx;

struct Tile {
  std::vector<unsigned char> px;  // T*T*4
  bool ok = false;
};

class Tiles {
 public:
  explicit Tiles(fs::path dir) : dir_(std::move(dir)) {}
  const Tile& get(const std::string& name) {
    auto it = cache_.find(name);
    if (it != cache_.end()) return it->second;
    Tile t;
    std::ifstream f(dir_ / (name + ".png"), std::ios::binary);
    if (f) {
      const std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
      int w = 0, h = 0, n = 0;
      unsigned char* d = stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), &w, &h, &n, 4);
      if (d) {
        t.px.resize(static_cast<std::size_t>(T * T * 4));
        for (int y = 0; y < T; ++y)
          for (int x = 0; x < T; ++x) {
            const int sx = x * w / T, sy = y * h / T;
            for (int k = 0; k < 4; ++k) t.px[static_cast<std::size_t>((y * T + x) * 4 + k)] = d[(sy * w + sx) * 4 + k];
          }
        t.ok = true;
        stbi_image_free(d);
      }
    }
    return cache_.emplace(name, std::move(t)).first->second;
  }

 private:
  fs::path dir_;
  std::map<std::string, Tile> cache_;
};

struct Canvas {
  int w, h;
  std::vector<unsigned char> px;
};

// Pega el tile (girado `rot` cuartos de vuelta en sentido horario) con alfa y un tinte multiplicativo (RRGGBB; 0xFFFFFF = sin tinte).
void blit(Canvas& cv, const Tile& t, int cx, int cy, int rot, unsigned tint) {
  if (!t.ok) return;
  const int tr = (tint >> 16) & 255, tg = (tint >> 8) & 255, tb = tint & 255;
  for (int y = 0; y < T; ++y)
    for (int x = 0; x < T; ++x) {
      int sx = x, sy = y;  // pixel del tile original que cae en (x, y) tras girar
      switch (rot & 3) {
        case 1: sx = y; sy = T - 1 - x; break;
        case 2: sx = T - 1 - x; sy = T - 1 - y; break;
        case 3: sx = T - 1 - y; sy = x; break;
        default: break;
      }
      const unsigned char* s = &t.px[static_cast<std::size_t>((sy * T + sx) * 4)];
      const int a = s[3];
      if (a == 0) continue;
      unsigned char* d = &cv.px[static_cast<std::size_t>(((cy * T + y) * cv.w + cx * T + x) * 4)];
      const int r = s[0] * tr / 255, g = s[1] * tg / 255, b = s[2] * tb / 255;
      d[0] = static_cast<unsigned char>((r * a + d[0] * (255 - a)) / 255);
      d[1] = static_cast<unsigned char>((g * a + d[1] * (255 - a)) / 255);
      d[2] = static_cast<unsigned char>((b * a + d[2] * (255 - a)) / 255);
      d[3] = 255;
    }
}

unsigned hash3(int a, int b, int c) {
  unsigned h = static_cast<unsigned>(a) * 73856093u ^ static_cast<unsigned>(b) * 19349663u ^ static_cast<unsigned>(c) * 83492791u;
  h ^= h >> 13;
  h *= 0x5bd1e995u;
  return h ^ (h >> 15);
}

unsigned mulTint(unsigned a, unsigned b) {
  const unsigned r = ((a >> 16) & 255) * ((b >> 16) & 255) / 255, g = ((a >> 8) & 255) * ((b >> 8) & 255) / 255, bl = (a & 255) * (b & 255) / 255;
  return (r << 16) | (g << 8) | bl;
}

}  // namespace

std::filesystem::path dungeonTilesDir(const std::filesystem::path& projectRoot) {
  std::error_code ec;
  const fs::path p = projectRoot / ".." / "Tiles" / "Dungeon";
  const auto canon = fs::weakly_canonical(p, ec);
  return ec ? p : canon;
}

bool renderDungeon(const DungeonPlan& plan, const DungeonSpec& spec, const fs::path& tilesDir, DungeonImage& out, std::string& error) {
  if (!plan.ok) {
    error = "plan vacío";
    return false;
  }
  std::error_code ec;
  if (!fs::is_directory(tilesDir, ec)) {
    error = "no existe la carpeta de tiles: " + tilesDir.string();
    return false;
  }
  // los PNG se leen una sola vez por carpeta: al editar a mano el plano se redibuja a cada pincelada
  static std::map<std::string, Tiles> caches;
  Tiles& tiles = caches.try_emplace(tilesDir.string(), tilesDir).first->second;
  const DungeonTheme& th = dungeonTheme(spec.theme);
  const unsigned floorTint = th.floorTint, wallTint = th.wallTint;
  Canvas cv{plan.cols * T, plan.rows * T, {}};
  cv.px.resize(static_cast<std::size_t>(cv.w * cv.h * 4));
  for (std::size_t i = 0; i < cv.px.size(); i += 4) {
    cv.px[i] = static_cast<unsigned char>((th.voidColor >> 16) & 255);
    cv.px[i + 1] = static_cast<unsigned char>((th.voidColor >> 8) & 255);
    cv.px[i + 2] = static_cast<unsigned char>(th.voidColor & 255);
    cv.px[i + 3] = 255;
  }
  if (!tiles.get("tile").ok || !tiles.get("wall").ok) {
    error = "faltan tile.png o wall.png en " + tilesDir.string();
    return false;
  }
  double damaged = 0.1;
  for (const char* id : {"mine"})
    if (spec.theme == id) damaged = 0.35;
  if (spec.theme == "crypt") damaged = 0.30;
  if (spec.theme == "swamp") damaged = 0.40;
  if (spec.theme == "tides" || spec.theme == "forge") damaged = 0.25;
  if (spec.theme == "temple") damaged = 0.0;

  // 1. suelos
  for (int r = 0; r < plan.rows; ++r)
    for (int c = 0; c < plan.cols; ++c) {
      const DFloor f = plan.at(c, r);
      if (f == DFloor::Void) continue;
      unsigned tint = floorTint;
      if (f == DFloor::Water) tint = mulTint(floorTint, 0xA0D0F5);
      if (f == DFloor::Grass) tint = mulTint(floorTint, 0xB5E39A);
      const int rot = (f == DFloor::Center || f == DFloor::Deco) ? 0 : static_cast<int>(hash3(c, r, 7) & 3);
      blit(cv, tiles.get(dungeonFloorTile(f)), c, r, rot, tint);
    }

  // 2. muros
  auto wallAt = [&](int c, int r, int d) {
    const int z = plan.zoneAt(c, r);
    const int nc = c + (d == 1) - (d == 3), nr = r + (d == 2) - (d == 0);
    if (plan.doorAt(c, r, d)) return false;
    const int nz = plan.zoneAt(nc, nr);
    if (nz < 0) return true;
    if (nz == z) return false;
    return !plan.doorAt(nc, nr, (d + 2) % 4);  // distinta sala: hay muro salvo que una puerta los una
  };
  for (int r = 0; r < plan.rows; ++r)
    for (int c = 0; c < plan.cols; ++c) {
      if (!plan.isFloor(c, r)) continue;
      bool w[4];
      for (int d = 0; d < 4; ++d) w[d] = wallAt(c, r, d);
      bool used[4] = {false, false, false, false};
      // esquinas: (N,O) giro 0 · (E,N) giro 1 · (S,E) giro 2 · (O,S) giro 3
      const int pairs[4][2] = {{0, 3}, {1, 0}, {2, 1}, {3, 2}};
      for (int k = 0; k < 4; ++k) {
        const int a = pairs[k][0], b = pairs[k][1];
        if (w[a] && w[b] && !used[a] && !used[b]) {
          used[a] = used[b] = true;
          blit(cv, tiles.get("wall_corner"), c, r, k, wallTint);
        }
      }
      for (int d = 0; d < 4; ++d) {
        if (!w[d] || used[d]) continue;
        const bool dmg = damaged > 0 && (hash3(c, r, d) % 1000) < static_cast<unsigned>(damaged * 1000);
        blit(cv, tiles.get(dmg ? "wall_damaged" : "wall"), c, r, d, wallTint);
      }
      // esquinas interiores: los dos lados abiertos pero la diagonal es muro
      const int diag[4][4] = {{0, 3, -1, -1}, {1, 0, 1, -1}, {2, 1, 1, 1}, {3, 2, -1, 1}};  // lados, dx, dy de la diagonal
      for (int k = 0; k < 4; ++k) {
        const int a = diag[k][0], b = diag[k][1];
        if (w[a] || w[b]) continue;
        if (plan.doorAt(c, r, a) || plan.doorAt(c, r, b)) continue;
        const int dc = (k == 0 || k == 3) ? -1 : 1, dr = (k == 0 || k == 1) ? -1 : 1;
        if (plan.zoneAt(c + dc, r + dr) == plan.zoneAt(c, r)) continue;
        // solo si los dos vecinos laterales son de esta misma zona (esquina de verdad)
        if (plan.zoneAt(c + dc, r) != plan.zoneAt(c, r) || plan.zoneAt(c, r + dr) != plan.zoneAt(c, r)) continue;
        blit(cv, tiles.get("inner_round"), c, r, k, wallTint);
      }
    }

  // 3. puertas
  for (const DungeonDoor& d : plan.doors) {
    const char* name = d.kind == 'c' ? "door_closed" : d.kind == 'o' ? "door_open" : d.kind == 's' ? "wall_secret" : "doorway";
    blit(cv, tiles.get(name), d.c, d.r, d.side, d.kind == 's' ? wallTint : 0xFFFFFF);
  }

  // 4. objetos (con un tinte suave del suelo para que no resalten como manchas blancas)
  const unsigned objTint = (((255 + ((floorTint >> 16) & 255)) / 2) << 16) | (((255 + ((floorTint >> 8) & 255)) / 2) << 8) | ((255 + (floorTint & 255)) / 2);
  for (const DungeonObj& o : plan.objs) {
    const Tile& t = tiles.get(o.tile);
    if (!t.ok) continue;
    blit(cv, t, o.c, o.r, o.rot, objTint);
  }
  out.w = cv.w;
  out.h = cv.h;
  out.rgba = std::move(cv.px);
  return true;
}

bool writeDungeonPng(const fs::path& path, const DungeonImage& img) {
  std::error_code ec;
  fs::create_directories(path.parent_path(), ec);
  std::ofstream f(path, std::ios::binary);
  if (!f) return false;
  stbi_write_png_to_func([](void* ctx, void* data, int size) { static_cast<std::ofstream*>(ctx)->write(static_cast<const char*>(data), size); }, &f, img.w, img.h, 4,
                         img.rgba.data(), img.w * 4);
  return static_cast<bool>(f);
}

}  // namespace dw
