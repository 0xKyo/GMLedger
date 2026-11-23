#include "map/Dungeon.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <queue>
#include <set>

#include "map/MapDoc.h"

namespace dw {

namespace {

struct Rng {
  std::uint64_t s;
  explicit Rng(std::uint64_t seed) : s(seed * 0x9E3779B97F4A7C15ull + 0x1234567ull) {}
  std::uint64_t next() {
    s += 0x9E3779B97F4A7C15ull;
    std::uint64_t z = s;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
  }
  int range(int a, int b) { return b <= a ? a : a + static_cast<int>(next() % static_cast<std::uint64_t>(b - a + 1)); }
  double unit() { return static_cast<double>(next() >> 11) / 9007199254740992.0; }
  bool chance(double p) { return unit() < p; }
};

const int kDx[4] = {0, 1, 0, -1};
const int kDy[4] = {-1, 0, 1, 0};

struct ThemeData {
  DungeonTheme th;
  std::vector<std::pair<DFloor, int>> floors;
  DFloor corridor;
  bool tracks;
  double damaged;
};

const std::vector<ThemeData>& themes() {
  static const std::vector<ThemeData> t = {
      {{"stone", "Piedra", 0xE6E9F0, 0xA9AEBB, 0x2A2C34}, {{DFloor::Grid, 5}, {DFloor::Plain, 2}, {DFloor::Cracked, 1}}, DFloor::Plain, false, 0.10},
      {{"mine", "Mina", 0xE3C9A6, 0xA58A68, 0x241D17}, {{DFloor::Plain, 4}, {DFloor::Cracked, 3}}, DFloor::Cracked, true, 0.35},
      {{"crypt", "Cripta", 0xD3D9D2, 0x8E968F, 0x1D211E}, {{DFloor::Grid, 3}, {DFloor::Cracked, 3}, {DFloor::Plain, 2}}, DFloor::Cracked, false, 0.30},
      {{"temple", "Templo", 0xFBEFC8, 0xCDB878, 0x2B2618}, {{DFloor::Grid, 3}, {DFloor::Plain, 2}, {DFloor::Center, 1}}, DFloor::Plain, false, 0.0},
      {{"swamp", "Ciénaga", 0xCFE3BF, 0x8CA079, 0x1B2418}, {{DFloor::Grass, 5}, {DFloor::Cracked, 1}, {DFloor::Plain, 1}}, DFloor::Grass, false, 0.40},
      {{"tides", "Mareas", 0xCBE1EE, 0x8FA9BA, 0x16222B}, {{DFloor::Grid, 3}, {DFloor::Cracked, 2}, {DFloor::Wood, 1}}, DFloor::Plain, false, 0.30},
      {{"forge", "Forja", 0xF0CDBB, 0xB08574, 0x2A1A16}, {{DFloor::Plain, 3}, {DFloor::Cracked, 2}, {DFloor::Grid, 1}}, DFloor::Plain, true, 0.20},
      {{"prison", "Prisión", 0xD2D6E0, 0x8A90A0, 0x1F2128}, {{DFloor::Plain, 4}, {DFloor::Grid, 2}}, DFloor::Plain, false, 0.10},
      {{"wood", "Madera", 0xEBD3AE, 0xA98B5D, 0x2A2016}, {{DFloor::Wood, 6}, {DFloor::Plain, 1}}, DFloor::Wood, false, 0.05},
  };
  return t;
}

const ThemeData& themeData(const std::string& id) {
  for (const auto& t : themes())
    if (id == t.th.id) return t;
  return themes().front();
}

DFloor parseFloor(const std::string& s, DFloor def) {
  if (s == "plain") return DFloor::Plain;
  if (s == "grid") return DFloor::Grid;
  if (s == "center") return DFloor::Center;
  if (s == "cracked") return DFloor::Cracked;
  if (s == "deco") return DFloor::Deco;
  if (s == "wood") return DFloor::Wood;
  if (s == "water") return DFloor::Water;
  if (s == "grass") return DFloor::Grass;
  return def;
}

// ----------------------------------------------------------------------------------------------- terreno de trabajo

struct Work {
  int cols = 0, rows = 0;
  std::vector<DFloor> floor;
  std::vector<std::int16_t> zone;  // -1 vacío · 0 pasillo · n sala
  std::vector<DungeonRoom> rooms;
  std::vector<DungeonDoor> doors;
  std::vector<std::pair<int, int>> stub;  // vestíbulo de entrada
  std::vector<DungeonObj> objs;
  std::vector<DungeonFoe> foes;
  std::set<std::pair<int, int>> taken;  // celdas con objeto
  std::set<std::pair<int, int>> keep;   // celdas que no se deben tapar (puertas)

  bool in(int c, int r) const { return c >= 1 && r >= 1 && c < cols - 1 && r < rows - 1; }
  std::size_t ix(int c, int r) const { return static_cast<std::size_t>(r * cols + c); }
  int zoneAt(int c, int r) const { return c >= 0 && r >= 0 && c < cols && r < rows ? zone[ix(c, r)] : -1; }
  bool isFloor(int c, int r) const { return zoneAt(c, r) >= 0; }
};

bool roomHas(const DungeonRoom& rm, int c, int r) {
  if (c < rm.x || r < rm.y || c >= rm.x + rm.w || r >= rm.y + rm.h) return false;
  if (!rm.round) return true;
  const double ax = rm.w / 2.0, ay = rm.h / 2.0;
  const double dx = (c + 0.5 - (rm.x + ax)) / ax, dy = (r + 0.5 - (rm.y + ay)) / ay;
  return dx * dx + dy * dy <= 1.02;
}

void roomSize(const DungeonRoomSpec& s, Rng& rng, int& w, int& h) {
  w = s.w;
  h = s.h;
  if (w > 0 && h > 0) return;
  if (s.size == "s") {
    w = rng.range(3, 4);
    h = rng.range(3, 4);
  } else if (s.size == "l") {
    w = rng.range(6, 8);
    h = rng.range(5, 7);
  } else if (s.size == "xl") {
    w = rng.range(8, 11);
    h = rng.range(7, 9);
  } else if (s.size == "hall") {
    w = rng.range(11, 15);
    h = rng.range(4, 5);
    if (rng.chance(0.5)) std::swap(w, h);
  } else {
    w = rng.range(4, 6);
    h = rng.range(4, 5);
  }
  if (s.shape == "round") w = h = std::max(5, std::max(w, h) | 1);
}

// Búsqueda de pasillo: Dijkstra con estado (celda, dirección) para penalizar los giros.
bool carve(Work& wk, std::pair<int, int> a, std::pair<int, int> b, std::vector<std::pair<int, int>>& path) {
  const int N = wk.cols * wk.rows;
  std::vector<float> dist(static_cast<std::size_t>(N) * 4, 1e9f);
  std::vector<int> prev(static_cast<std::size_t>(N) * 4, -1);
  struct Node {
    float f;
    int id;
    bool operator<(const Node& o) const { return f > o.f; }
  };
  std::priority_queue<Node> pq;
  auto ring = [&](int c, int r) {
    for (int dy = -1; dy <= 1; ++dy)
      for (int dx = -1; dx <= 1; ++dx)
        if (wk.zoneAt(c + dx, r + dy) > 0) return true;
    return false;
  };
  auto blocked = [&](int c, int r) { return !wk.in(c, r) || wk.zoneAt(c, r) > 0; };
  if (blocked(a.first, a.second) || blocked(b.first, b.second)) return false;
  for (int d = 0; d < 4; ++d) {
    const int id = (a.second * wk.cols + a.first) * 4 + d;
    dist[static_cast<std::size_t>(id)] = 0;
    pq.push({0.0f, id});
  }
  int goal = -1;
  while (!pq.empty()) {
    const Node n = pq.top();
    pq.pop();
    if (n.f > dist[static_cast<std::size_t>(n.id)] + 0.6f * static_cast<float>(std::abs(n.id / 4 % wk.cols - b.first) + std::abs(n.id / 4 / wk.cols - b.second)) + 1e-3f) continue;
    const int cell = n.id / 4, dir = n.id % 4, c = cell % wk.cols, r = cell / wk.cols;
    if (c == b.first && r == b.second) {
      goal = n.id;
      break;
    }
    for (int d = 0; d < 4; ++d) {
      const int nc = c + kDx[d], nr = r + kDy[d];
      if (blocked(nc, nr)) continue;
      float cost = wk.zoneAt(nc, nr) == 0 ? 0.6f : 1.0f;
      if (ring(nc, nr) && !(nc == b.first && nr == b.second)) cost += 2.0f;
      if (d != dir) cost += 1.2f;
      const int nid = (nr * wk.cols + nc) * 4 + d;
      const float nd = dist[static_cast<std::size_t>(n.id)] + cost;
      if (nd < dist[static_cast<std::size_t>(nid)]) {
        dist[static_cast<std::size_t>(nid)] = nd;
        prev[static_cast<std::size_t>(nid)] = n.id;
        pq.push({nd + 0.6f * static_cast<float>(std::abs(nc - b.first) + std::abs(nr - b.second)), nid});
      }
    }
  }
  if (goal < 0) return false;
  path.clear();
  for (int id = goal; id >= 0; id = prev[static_cast<std::size_t>(id)]) path.push_back({id / 4 % wk.cols, id / 4 / wk.cols});
  std::reverse(path.begin(), path.end());
  return true;
}

struct Port {
  int oc, orow;  // celda de la sala que lleva la puerta
  int side;
  int pc, pr;    // celda de pasillo justo afuera
};

// Elige una puerta en el lado `side` de la sala `ri`, evitando las ya usadas.
bool pickPort(const Work& wk, int ri, int side, Rng& rng, const std::vector<Port>& used, Port& out) {
  const DungeonRoom& rm = wk.rooms[static_cast<std::size_t>(ri)];
  const bool horiz = side == 0 || side == 2;  // el lado es una fila (N/S) o una columna (E/O)
  const int len = horiz ? rm.w : rm.h;
  for (int attempt = 0; attempt < 12; ++attempt) {
    int off = len >= 3 ? rng.range(1, len - 2) : rng.range(0, len - 1);
    if (attempt >= 8) off = rng.range(0, len - 1);
    int oc = 0, orow = 0;
    if (horiz) {
      oc = rm.x + off;
      orow = side == 0 ? rm.y : rm.y + rm.h - 1;
      // celda más externa de esa columna (salas redondas)
      while (!roomHas(rm, oc, orow) && orow >= rm.y && orow < rm.y + rm.h) orow += side == 0 ? 1 : -1;
    } else {
      orow = rm.y + off;
      oc = side == 3 ? rm.x : rm.x + rm.w - 1;
      while (!roomHas(rm, oc, orow) && oc >= rm.x && oc < rm.x + rm.w) oc += side == 3 ? 1 : -1;
    }
    if (!roomHas(rm, oc, orow)) continue;
    bool clash = false;
    for (const Port& u : used)
      if (std::abs(u.oc - oc) + std::abs(u.orow - orow) <= 1) clash = true;
    if (clash && attempt < 11) continue;
    out = {oc, orow, side, oc + kDx[side], orow + kDy[side]};
    if (!wk.in(out.pc, out.pr) || wk.zoneAt(out.pc, out.pr) > 0) continue;
    return true;
  }
  return false;
}

int sideToward(const DungeonRoom& a, const DungeonRoom& b) {
  const double dx = (b.x + b.w / 2.0) - (a.x + a.w / 2.0), dy = (b.y + b.h / 2.0) - (a.y + a.h / 2.0);
  if (std::abs(dx) > std::abs(dy)) return dx > 0 ? 1 : 3;
  return dy > 0 ? 2 : 0;
}

char doorKind(const std::string& s, Rng& rng) {
  if (s == "closed") return 'c';
  if (s == "open") return 'o';
  if (s == "doorway") return 'a';
  if (s == "secret") return 's';
  const int v = rng.range(0, 9);
  return v < 4 ? 'c' : v < 6 ? 'o' : 'a';
}

// ----------------------------------------------------------------------------------------------- objetos

enum class Where { Wall, Center, Any };

struct PropInfo {
  const char* tile;
  Where where;
};

const std::map<std::string, PropInfo>& propTable() {
  static const std::map<std::string, PropInfo> t = {
      {"barrel", {"barrel", Where::Wall}},           {"barrels", {"barrels", Where::Wall}},
      {"barrels_stacked", {"barrels_stacked", Where::Wall}}, {"crate", {"crate", Where::Wall}},
      {"crate_small", {"crate_small", Where::Any}},  {"chest", {"chest", Where::Wall}},
      {"bed", {"bed", Where::Wall}},                 {"bed_luxurious", {"bed_luxurious", Where::Wall}},
      {"coffin", {"coffin", Where::Wall}},           {"cart", {"cart", Where::Any}},
      {"campfire", {"campfire", Where::Center}},     {"statue", {"dragon", Where::Center}},
      {"dragon", {"dragon", Where::Center}},         {"plants", {"plants", Where::Any}},
      {"puddle", {"puddle", Where::Any}},            {"tree", {"tree", Where::Any}},
      {"chair", {"chair", Where::Any}},              {"table", {"table", Where::Center}},
      {"trap", {"trap", Where::Any}},                {"trapdoor", {"trapdoor_round", Where::Wall}},
      {"trapdoor_square", {"trapdoor_square", Where::Any}}, {"stairs", {"stairs_down", Where::Wall}},
      {"arrow", {"arrow", Where::Any}},              {"planks", {"planks", Where::Any}},
      {"carpet", {"carpet", Where::Center}},
  };
  return t;
}

struct RoomCtx {
  int idx;  // 0-based
  const DungeonRoom* rm;
};

bool freeSpot(const Work& wk, int c, int r) { return !wk.taken.count({c, r}) && !wk.keep.count({c, r}); }

// celdas de la sala con un muro (o vacío) al lado → vector de (celda, lado del muro)
std::vector<std::tuple<int, int, int>> wallCells(const Work& wk, const DungeonRoom& rm) {
  std::vector<std::tuple<int, int, int>> v;
  for (int r = rm.y; r < rm.y + rm.h; ++r)
    for (int c = rm.x; c < rm.x + rm.w; ++c) {
      if (!roomHas(rm, c, r)) continue;
      for (int d = 0; d < 4; ++d)
        if (!wk.isFloor(c + kDx[d], r + kDy[d]) && freeSpot(wk, c, r)) {
          v.emplace_back(c, r, d);
          break;
        }
    }
  return v;
}

std::vector<std::pair<int, int>> innerCells(const Work& wk, const DungeonRoom& rm) {
  std::vector<std::pair<int, int>> v;
  for (int r = rm.y; r < rm.y + rm.h; ++r)
    for (int c = rm.x; c < rm.x + rm.w; ++c)
      if (roomHas(rm, c, r) && freeSpot(wk, c, r)) v.push_back({c, r});
  return v;
}

void put(Work& wk, int c, int r, const std::string& tile, int rot) {
  wk.objs.push_back({c, r, rot, tile});
  wk.taken.insert({c, r});
}

void placeProp(Work& wk, const DungeonRoom& rm, const std::string& token, Rng& rng) {
  std::string name = token;
  int count = 1;
  if (const auto p = token.find(':'); p != std::string::npos) {
    name = token.substr(0, p);
    count = std::max(1, std::atoi(token.c_str() + p + 1));
  }
  const auto it = propTable().find(name);
  const PropInfo info = it != propTable().end() ? it->second : PropInfo{nullptr, Where::Any};
  const std::string tile = info.tile ? info.tile : name;  // también vale el nombre de un PNG
  const Where where = info.where;
  if (name == "table") {  // una fila de mesas horizontal, con sillas
    const auto cells = innerCells(wk, rm);
    for (int k = 0; k < count && !cells.empty(); ++k) {
      for (int attempt = 0; attempt < 30; ++attempt) {
        const auto [c0, r0] = cells[static_cast<std::size_t>(rng.range(0, static_cast<int>(cells.size()) - 1))];
        const int len = 2;
        bool ok = true;
        for (int i = 0; i < len; ++i) ok &= roomHas(rm, c0 + i, r0) && freeSpot(wk, c0 + i, r0) && c0 + i < rm.x + rm.w - 1 && c0 > rm.x && r0 > rm.y && r0 < rm.y + rm.h - 1;
        if (!ok) continue;
        for (int i = 0; i < len; ++i) put(wk, c0 + i, r0, "table", 0);
        if (freeSpot(wk, c0, r0 + 1) && roomHas(rm, c0, r0 + 1)) put(wk, c0, r0 + 1, "chair", 2);
        if (freeSpot(wk, c0 + 1, r0 - 1) && roomHas(rm, c0 + 1, r0 - 1)) put(wk, c0 + 1, r0 - 1, "chair", 0);
        break;
      }
    }
    return;
  }
  for (int k = 0; k < count; ++k) {
    if (where == Where::Wall) {
      auto cells = wallCells(wk, rm);
      if (cells.empty()) return;
      const auto [c, r, d] = cells[static_cast<std::size_t>(rng.range(0, static_cast<int>(cells.size()) - 1))];
      put(wk, c, r, tile, d);
    } else {
      auto cells = innerCells(wk, rm);
      if (cells.empty()) return;
      if (where == Where::Center) {  // las más centradas primero
        const double mx = rm.x + rm.w / 2.0, my = rm.y + rm.h / 2.0;
        std::sort(cells.begin(), cells.end(), [&](auto a, auto b) {
          return std::hypot(a.first + 0.5 - mx, a.second + 0.5 - my) < std::hypot(b.first + 0.5 - mx, b.second + 0.5 - my);
        });
        const int n = std::min<int>(static_cast<int>(cells.size()), 3 + 2 * k);
        const auto [c, r] = cells[static_cast<std::size_t>(rng.range(0, n - 1))];
        put(wk, c, r, tile, 0);
      } else {
        const auto [c, r] = cells[static_cast<std::size_t>(rng.range(0, static_cast<int>(cells.size()) - 1))];
        put(wk, c, r, tile, rng.range(0, 3));
      }
    }
  }
}

void applyLayout(Work& wk, int ri, const DungeonRoomSpec& spec, Rng& rng) {
  const DungeonRoom& rm = wk.rooms[static_cast<std::size_t>(ri)];
  const std::string& lay = spec.layout;
  if (lay.empty()) return;
  const int cx = rm.x + rm.w / 2;
  if (lay == "pews" || lay == "aisle") {
    if (rm.w >= 5)
      for (int r = rm.y; r < rm.y + rm.h; ++r)
        if (roomHas(rm, cx, r) && freeSpot(wk, cx, r)) put(wk, cx, r, "carpet", 0);
    if (lay == "pews" && rm.w >= 7 && rm.h >= 5)
      for (int r = rm.y + 2; r < rm.y + rm.h - 1; r += 2)
        for (int c = rm.x + 1; c < rm.x + rm.w - 1; ++c) {
          if (std::abs(c - cx) < 2 || !roomHas(rm, c, r) || !freeSpot(wk, c, r)) continue;
          put(wk, c, r, "chair", 0);
        }
  } else if (lay == "longtable") {
    const int r = rm.y + rm.h / 2;
    for (int c = rm.x + 2; c < rm.x + rm.w - 2; ++c) {
      if (!freeSpot(wk, c, r) || !roomHas(rm, c, r)) continue;
      put(wk, c, r, "table", 0);
      if (rm.h >= 5 && (c - rm.x) % 2 == 0) {
        if (freeSpot(wk, c, r - 1)) put(wk, c, r - 1, "chair", 2);
        if (freeSpot(wk, c, r + 1)) put(wk, c, r + 1, "chair", 0);
      }
    }
  } else if (lay == "cauldron") {
    const int cy = rm.y + rm.h / 2;
    if (freeSpot(wk, cx, cy)) put(wk, cx, cy, "campfire", 0);
    for (int d = 0; d < 4; ++d)
      if (rng.chance(0.6) && freeSpot(wk, cx + 2 * kDx[d], cy + 2 * kDy[d]) && roomHas(rm, cx + 2 * kDx[d], cy + 2 * kDy[d])) put(wk, cx + 2 * kDx[d], cy + 2 * kDy[d], "puddle", rng.range(0, 3));
  } else if (lay == "bridge") {
    if (rm.w >= rm.h) {
      const int r = rm.y + rm.h / 2;
      for (int c = rm.x; c < rm.x + rm.w; ++c)
        if (roomHas(rm, c, r) && freeSpot(wk, c, r)) put(wk, c, r, "bridge", 1);
    } else {
      for (int r = rm.y; r < rm.y + rm.h; ++r)
        if (roomHas(rm, cx, r) && freeSpot(wk, cx, r)) put(wk, cx, r, "bridge", 0);
    }
  }
}

DFloor pickFloor(const ThemeData& td, Rng& rng) {
  int total = 0;
  for (const auto& f : td.floors) total += f.second;
  int v = rng.range(0, total - 1);
  for (const auto& f : td.floors) {
    if (v < f.second) return f.first;
    v -= f.second;
  }
  return DFloor::Plain;
}

// ----------------------------------------------------------------------------------------------- generación

bool attempt(const DungeonSpec& spec, std::uint32_t seed, int growth, DungeonPlan& out) {
  Rng rng(seed);
  const ThemeData& td = themeData(spec.theme);
  const int n = static_cast<int>(spec.rooms.size());
  if (n == 0) return false;

  std::vector<int> W(static_cast<std::size_t>(n)), H(static_cast<std::size_t>(n));
  int area = 0;
  for (int i = 0; i < n; ++i) {
    roomSize(spec.rooms[static_cast<std::size_t>(i)], rng, W[static_cast<std::size_t>(i)], H[static_cast<std::size_t>(i)]);
    area += W[static_cast<std::size_t>(i)] * H[static_cast<std::size_t>(i)];
  }
  Work wk;
  {
    const double side = std::sqrt(area * 6.0) * (1.0 + 0.08 * growth);
    wk.cols = spec.cols > 0 ? spec.cols + growth * 3 : std::max(28, static_cast<int>(side * 1.25) + 8);
    wk.rows = spec.rows > 0 ? spec.rows + growth * 2 : std::max(22, static_cast<int>(side * 0.95) + 8);
  }
  wk.floor.assign(static_cast<std::size_t>(wk.cols * wk.rows), DFloor::Void);
  wk.zone.assign(wk.floor.size(), -1);

  // 1. salas
  const int gap = 3, edge = 6;
  for (int i = 0; i < n; ++i) {
    const auto& rs = spec.rooms[static_cast<std::size_t>(i)];
    const int w = W[static_cast<std::size_t>(i)], h = H[static_cast<std::size_t>(i)];
    if (w + 2 * edge >= wk.cols || h + 2 * edge >= wk.rows) return false;
    int anchor = rs.from > 0 && rs.from <= i ? rs.from - 1 : i - 1;
    DungeonRoom best;
    double bestScore = 1e18;
    const double target = rng.range(9, 17);
    for (int s = 0; s < 90; ++s) {
      DungeonRoom cand;
      cand.w = w;
      cand.h = h;
      cand.round = rs.shape == "round";
      cand.x = rng.range(edge, wk.cols - w - edge);
      cand.y = rng.range(edge, wk.rows - h - edge);
      bool ok = true;
      for (const DungeonRoom& o : wk.rooms)
        if (cand.x < o.x + o.w + gap && o.x < cand.x + cand.w + gap && cand.y < o.y + o.h + gap && o.y < cand.y + cand.h + gap) {
          ok = false;
          break;
        }
      if (!ok) continue;
      double score = rng.unit();
      if (anchor >= 0) {
        const DungeonRoom& an = wk.rooms[static_cast<std::size_t>(anchor)];
        score = std::fabs(std::hypot(cand.x + w / 2.0 - (an.x + an.w / 2.0), cand.y + h / 2.0 - (an.y + an.h / 2.0)) - target) + rng.unit();
      }
      if (score < bestScore) {
        bestScore = score;
        best = cand;
      }
    }
    if (bestScore > 1e17) return false;
    wk.rooms.push_back(best);
    for (int r = best.y; r < best.y + best.h; ++r)
      for (int c = best.x; c < best.x + best.w; ++c)
        if (roomHas(best, c, r)) wk.zone[wk.ix(c, r)] = static_cast<std::int16_t>(i + 1);
  }

  // 2. pasillos: la cadena de salas en orden, los enlaces `from`, los extra y algunos lazos
  struct Link {
    int a, b;
    std::string door;
  };
  std::vector<Link> links;
  for (int i = 1; i < n; ++i) {
    const int from = spec.rooms[static_cast<std::size_t>(i)].from;
    links.push_back({from > 0 && from <= i ? from - 1 : i - 1, i, spec.rooms[static_cast<std::size_t>(i)].door});
  }
  for (const DungeonLink& e : spec.extra)
    if (e.a >= 1 && e.b >= 1 && e.a <= n && e.b <= n && e.a != e.b) links.push_back({e.a - 1, e.b - 1, e.door});
  for (int k = 0; k < spec.loops; ++k) {
    const int a = rng.range(0, n - 1), b = rng.range(0, n - 1);
    if (a == b) continue;
    bool dup = false;
    for (const Link& l : links) dup |= (l.a == a && l.b == b) || (l.a == b && l.b == a);
    const DungeonRoom &ra = wk.rooms[static_cast<std::size_t>(a)], &rb = wk.rooms[static_cast<std::size_t>(b)];
    if (!dup && std::hypot(ra.x + ra.w / 2.0 - rb.x - rb.w / 2.0, ra.y + ra.h / 2.0 - rb.y - rb.h / 2.0) < 24) links.push_back({a, b, "loop"});
  }
  std::vector<std::vector<Port>> used(static_cast<std::size_t>(n));
  const std::size_t mandatory = static_cast<std::size_t>(n - 1) + spec.extra.size();
  for (std::size_t li = 0; li < links.size(); ++li) {
    const Link& l = links[li];
    const bool optional = li >= mandatory || l.door == "loop";
    const DungeonRoom &ra = wk.rooms[static_cast<std::size_t>(l.a)], &rb = wk.rooms[static_cast<std::size_t>(l.b)];
    const int sa = sideToward(ra, rb), sb = sideToward(rb, ra);
    Port pa, pb;
    if (!pickPort(wk, l.a, sa, rng, used[static_cast<std::size_t>(l.a)], pa) || !pickPort(wk, l.b, sb, rng, used[static_cast<std::size_t>(l.b)], pb)) {
      if (optional) continue;
      return false;
    }
    std::vector<std::pair<int, int>> path;
    if (!carve(wk, {pa.pc, pa.pr}, {pb.pc, pb.pr}, path)) {
      if (optional) continue;
      return false;
    }
    for (const auto& [c, r] : path)
      if (wk.zoneAt(c, r) < 0) {
        wk.zone[wk.ix(c, r)] = 0;
        wk.floor[wk.ix(c, r)] = td.corridor;
      }
    used[static_cast<std::size_t>(l.a)].push_back(pa);
    used[static_cast<std::size_t>(l.b)].push_back(pb);
    const char kind = doorKind(l.door == "loop" ? "" : l.door, rng);
    wk.doors.push_back({pa.oc, pa.orow, pa.side, kind});
    wk.doors.push_back({pb.oc, pb.orow, pb.side, kind});
  }

  // 3. entrada: un vestíbulo de 4 celdas pegado a la sala 1, por el lado menos usado
  if (spec.entrance != "none") {
    const DungeonRoom& r0 = wk.rooms[0];
    int firstSide = n > 1 ? sideToward(r0, wk.rooms[1]) : 0;
    std::vector<int> sides;
    for (int d = 0; d < 4; ++d)
      if (d != firstSide) sides.push_back(d);
    sides.push_back(firstSide);
    std::sort(sides.begin(), sides.end(), [&](int x, int y) { return ((x + 2) % 4 == firstSide ? 0 : 1) < ((y + 2) % 4 == firstSide ? 0 : 1); });
    bool done = false;
    for (int side : sides) {
      for (int tries = 0; tries < 10 && !done; ++tries) {
        Port p;
        if (!pickPort(wk, 0, side, rng, used[0], p)) break;
        std::vector<std::pair<int, int>> cells;
        bool ok = true;
        for (int k = 0; k < 4 && ok; ++k) {
          const int c = p.pc + kDx[side] * k, r = p.pr + kDy[side] * k;
          ok = wk.in(c, r) && wk.zoneAt(c, r) < 0;
          for (int dy = -1; dy <= 1 && ok; ++dy)
            for (int dx = -1; dx <= 1 && ok; ++dx)
              if (k > 0 && wk.zoneAt(c + dx, r + dy) >= 0) ok = false;
          cells.push_back({c, r});
        }
        if (!ok) continue;
        for (const auto& [c, r] : cells) {
          wk.zone[wk.ix(c, r)] = 0;
          wk.floor[wk.ix(c, r)] = td.corridor;
        }
        wk.stub = cells;
        wk.doors.push_back({p.oc, p.orow, p.side, spec.entrance == "gate" ? 'a' : 'c'});
        used[0].push_back(p);
        done = true;
      }
      if (done) break;
    }
  }

  // 4. suelos
  for (int i = 0; i < n; ++i) {
    const auto& rs = spec.rooms[static_cast<std::size_t>(i)];
    const DungeonRoom& rm = wk.rooms[static_cast<std::size_t>(i)];
    DFloor base = rs.flooded ? DFloor::Water : parseFloor(rs.floor, pickFloor(td, rng));
    if (rs.layout == "bridge") base = DFloor::Water;
    const bool deco = rs.floor == "deco";
    for (int r = rm.y; r < rm.y + rm.h; ++r)
      for (int c = rm.x; c < rm.x + rm.w; ++c) {
        if (!roomHas(rm, c, r)) continue;
        DFloor f = base;
        if (deco) f = ((c + r) % 2 == 0) ? DFloor::Deco : DFloor::Grid;
        else if (base == DFloor::Grid || base == DFloor::Plain) {
          if (rng.chance(0.07)) f = DFloor::Cracked;
        }
        if (base != DFloor::Water && (rm.w >= 7 && rm.h >= 6) && c == rm.x + rm.w / 2 && r == rm.y + rm.h / 2 && !deco && rs.layout.empty()) f = DFloor::Center;
        wk.floor[wk.ix(c, r)] = f;
      }
  }
  // zonas de paso: la puerta y la celda siguiente no se tapan con muebles
  for (const DungeonDoor& d : wk.doors) {
    wk.keep.insert({d.c, d.r});
    wk.keep.insert({d.c - kDx[d.side], d.r - kDy[d.side]});
  }

  // 5. mobiliario, diseños, escaleras y enemigos
  for (int i = 0; i < n; ++i) {
    const auto& rs = spec.rooms[static_cast<std::size_t>(i)];
    const DungeonRoom rm = wk.rooms[static_cast<std::size_t>(i)];
    applyLayout(wk, i, rs, rng);
    if (rs.stairs) placeProp(wk, rm, "stairs", rng);
    for (const std::string& p : rs.props) placeProp(wk, rm, p, rng);
  }
  for (int i = 0; i < n; ++i) {
    const auto& rs = spec.rooms[static_cast<std::size_t>(i)];
    const DungeonRoom rm = wk.rooms[static_cast<std::size_t>(i)];
    auto cells = innerCells(wk, rm);
    std::set<std::pair<int, int>> mine;
    for (const std::string& label : rs.foes) {
      if (cells.empty()) break;
      for (int t = 0; t < 20; ++t) {
        const auto cell = cells[static_cast<std::size_t>(rng.range(0, static_cast<int>(cells.size()) - 1))];
        if (mine.count(cell)) continue;
        mine.insert(cell);
        wk.foes.push_back({i + 1, cell.first, cell.second, label});
        break;
      }
    }
  }

  out.workCols = wk.cols;
  out.workRows = wk.rows;

  // 6. recorte al contenido, con un margen de una celda
  int minC = wk.cols, minR = wk.rows, maxC = -1, maxR = -1;
  for (int r = 0; r < wk.rows; ++r)
    for (int c = 0; c < wk.cols; ++c)
      if (wk.zoneAt(c, r) >= 0) {
        minC = std::min(minC, c);
        maxC = std::max(maxC, c);
        minR = std::min(minR, r);
        maxR = std::max(maxR, r);
      }
  if (maxC < 0) return false;
  minC -= 1;
  minR -= 1;
  out.cols = maxC - minC + 2;
  out.rows = maxR - minR + 2;
  out.floor.assign(static_cast<std::size_t>(out.cols * out.rows), DFloor::Void);
  out.zone.assign(out.floor.size(), -1);
  for (int r = 0; r < out.rows; ++r)
    for (int c = 0; c < out.cols; ++c) {
      const int sc = c + minC, sr = r + minR;
      if (sc < 0 || sr < 0 || sc >= wk.cols || sr >= wk.rows) continue;
      out.floor[static_cast<std::size_t>(r * out.cols + c)] = wk.floor[wk.ix(sc, sr)];
      out.zone[static_cast<std::size_t>(r * out.cols + c)] = wk.zone[wk.ix(sc, sr)];
    }
  for (DungeonRoom rm : wk.rooms) {
    rm.x -= minC;
    rm.y -= minR;
    out.rooms.push_back(rm);
  }
  for (DungeonDoor d : wk.doors) {
    d.c -= minC;
    d.r -= minR;
    out.doors.push_back(d);
  }
  for (DungeonObj o : wk.objs) {
    o.c -= minC;
    o.r -= minR;
    out.objs.push_back(o);
  }
  for (DungeonFoe f : wk.foes) {
    f.c -= minC;
    f.r -= minR;
    out.foes.push_back(f);
  }

  // 7. fichas de los personajes (en el vestíbulo, en fila de marcha) y flecha de entrada
  if (wk.stub.size() == 4) {
    for (std::size_t k = 1; k < 4; ++k) out.party.push_back({wk.stub[k].first - minC, wk.stub[k].second - minR});
    out.party.push_back({wk.stub[0].first - minC, wk.stub[0].second - minR});
    const DungeonDoor& ed = wk.doors.back();
    const int rot = (ed.side + 2) % 4;  // apunta hacia adentro
    out.objs.push_back({wk.stub[2].first - minC, wk.stub[2].second - minR, rot, "arrow"});
  } else {
    const auto cells = innerCells(wk, wk.rooms[0]);
    for (std::size_t k = 0; k < 4 && k < cells.size(); ++k) out.party.push_back({cells[k].first - minC, cells[k].second - minR});
  }
  out.ok = true;
  return true;
}

}  // namespace

const DungeonDoor* DungeonPlan::doorAt(int c, int r, int side) const {
  for (const DungeonDoor& d : doors)
    if (d.c == c && d.r == r && d.side == side) return &d;
  return nullptr;
}

const std::vector<DungeonTheme>& dungeonThemes() {
  static const std::vector<DungeonTheme> v = [] {
    std::vector<DungeonTheme> r;
    for (const auto& t : themes()) r.push_back(t.th);
    return r;
  }();
  return v;
}

const DungeonTheme& dungeonTheme(const std::string& id) { return themeData(id).th; }

const char* dungeonFloorTile(DFloor f) {
  switch (f) {
    case DFloor::Plain: return "tile";
    case DFloor::Grid: return "tiles";
    case DFloor::Center: return "tiles_center";
    case DFloor::Cracked: return "tiles_cracked";
    case DFloor::Deco: return "tiles_decorative";
    case DFloor::Wood: return "wood";
    case DFloor::Water: return "water";
    case DFloor::Grass: return "grass";
    default: return "";
  }
}

DungeonPlan generateDungeon(const DungeonSpec& spec) {
  DungeonPlan plan;
  for (int tryNo = 0; tryNo < 200; ++tryNo) {
    DungeonPlan p;
    const std::uint32_t seed = spec.seed + static_cast<std::uint32_t>(tryNo) * 7919u;
    if (attempt(spec, seed, tryNo / 6, p)) {
      p.usedSeed = seed;
      return p;
    }
  }
  return plan;  // ok = false
}

DungeonSpec randomDungeonSpec(const std::string& name, const std::string& theme, std::uint32_t seed, int rooms) {
  DungeonSpec s;
  s.name = name;
  s.theme = theme;
  s.seed = seed;
  s.loops = std::max(0, rooms / 5);
  Rng rng(seed ^ 0xA5A5u);
  static const char* sizes[] = {"s", "m", "m", "l", "m", "s", "l", "xl", "m", "hall"};
  static const std::vector<std::vector<std::string>> pools = {
      {"barrel:2", "crate"}, {"chest"}, {"table", "chair:2"}, {"bed", "chest"}, {"coffin:2"}, {"barrels", "crate_small:2"}, {"plants:2", "puddle"}, {"trap"}, {}, {"campfire"}};
  for (int i = 0; i < std::max(2, rooms); ++i) {
    DungeonRoomSpec r;
    r.name = "Sala " + std::to_string(i + 1);
    r.size = i == 0 ? "m" : sizes[rng.range(0, 9)];
    if (r.size == "xl" && rng.chance(0.4)) r.shape = "round";
    r.props = pools[static_cast<std::size_t>(rng.range(0, static_cast<int>(pools.size()) - 1))];
    if (i > 0 && rng.chance(0.55)) r.foes.push_back("Enemigo " + std::to_string(i + 1));
    if (i == rooms - 1) r.stairs = true;
    s.rooms.push_back(std::move(r));
  }
  return s;
}

// ----------------------------------------------------------------------------------------------- JSON

Json DungeonSpec::toJson() const {
  Json j = Json::object({{"name", name}, {"theme", theme}, {"seed", seed}, {"entrance", entrance}});
  if (cols > 0) j["cols"] = cols;
  if (rows > 0) j["rows"] = rows;
  if (loops > 0) j["loops"] = loops;
  Json rs = Json::array();
  for (const auto& r : rooms) {
    Json o = Json::object({{"name", r.name}});
    if (!r.note.empty()) o["note"] = r.note;
    if (r.size != "m") o["size"] = r.size;
    if (r.w > 0) o["w"] = r.w;
    if (r.h > 0) o["h"] = r.h;
    if (r.shape != "rect") o["shape"] = r.shape;
    if (!r.floor.empty()) o["floor"] = r.floor;
    if (!r.layout.empty()) o["layout"] = r.layout;
    if (!r.props.empty()) o["props"] = r.props;
    if (!r.foes.empty()) o["foes"] = r.foes;
    if (r.from > 0) o["from"] = r.from;
    if (!r.door.empty()) o["door"] = r.door;
    if (r.flooded) o["flooded"] = true;
    if (r.stairs) o["stairs"] = true;
    rs.push_back(std::move(o));
  }
  j["rooms"] = std::move(rs);
  if (!extra.empty()) {
    Json ex = Json::array();
    for (const auto& e : extra) ex.push_back(Json::object({{"a", e.a}, {"b", e.b}, {"door", e.door}}));
    j["extra"] = std::move(ex);
  }
  return j;
}

DungeonSpec DungeonSpec::fromJson(const Json& j) {
  DungeonSpec s;
  if (!j.is_object()) return s;
  auto str = [](const Json& o, const char* k, const std::string& d) { return o.contains(k) && o[k].is_string() ? o[k].get<std::string>() : d; };
  auto num = [](const Json& o, const char* k, int d) { return o.contains(k) && o[k].is_number() ? o[k].get<int>() : d; };
  s.name = str(j, "name", "");
  s.theme = str(j, "theme", "stone");
  s.seed = static_cast<std::uint32_t>(num(j, "seed", 1));
  s.cols = num(j, "cols", 0);
  s.rows = num(j, "rows", 0);
  s.loops = num(j, "loops", 0);
  s.entrance = str(j, "entrance", "door");
  if (j.contains("rooms") && j["rooms"].is_array())
    for (const auto& o : j["rooms"]) {
      DungeonRoomSpec r;
      r.name = str(o, "name", "");
      r.note = str(o, "note", "");
      r.size = str(o, "size", "m");
      r.w = num(o, "w", 0);
      r.h = num(o, "h", 0);
      r.shape = str(o, "shape", "rect");
      r.floor = str(o, "floor", "");
      r.layout = str(o, "layout", "");
      r.from = num(o, "from", 0);
      r.door = str(o, "door", "");
      r.flooded = o.contains("flooded") && o["flooded"].is_boolean() && o["flooded"].get<bool>();
      r.stairs = o.contains("stairs") && o["stairs"].is_boolean() && o["stairs"].get<bool>();
      for (const char* key : {"props", "foes"})
        if (o.contains(key) && o[key].is_array())
          for (const auto& v : o[key])
            if (v.is_string()) (std::string(key) == "props" ? r.props : r.foes).push_back(v.get<std::string>());
      s.rooms.push_back(std::move(r));
    }
  if (j.contains("extra") && j["extra"].is_array())
    for (const auto& o : j["extra"]) s.extra.push_back({num(o, "a", 0), num(o, "b", 0), str(o, "door", "secret")});
  return s;
}

// ----------------------------------------------------------------------------------------------- mapa

MapDoc dungeonMapDoc(const DungeonSpec& spec, const DungeonPlan& plan, const std::string& imageRel) {
  MapDoc d;
  d.image = imageRel;
  d.imageW = plan.cols * kDungeonCellPx;
  d.imageH = plan.rows * kDungeonCellPx;
  d.grid.type = "square";
  d.grid.size = static_cast<float>(kDungeonCellPx);
  d.grid.color = "#000000";
  d.grid.opacity = 0.10f;
  d.scale.unit = "m";
  d.scale.unitsPerCell = 1.5f;
  const float px = static_cast<float>(kDungeonCellPx);
  for (std::size_t i = 0; i < plan.rooms.size(); ++i) {
    const DungeonRoom& r = plan.rooms[i];
    MapPin p;
    p.id = "dg-room-" + std::to_string(i + 1);
    p.x = (static_cast<float>(r.x) + static_cast<float>(r.w) * 0.5f) * px;
    p.y = (static_cast<float>(r.y) + static_cast<float>(r.h) * 0.5f) * px;
    p.icon = "poi";
    p.label = std::to_string(i + 1) + ". " + (i < spec.rooms.size() ? spec.rooms[i].name : std::string());
    p.color = "#e0b84a";
    d.pins.push_back(std::move(p));
  }
  static const char* colors[4] = {"#4caf50", "#9c27b0", "#f44336", "#ffeb3b"};
  for (std::size_t i = 0; i < plan.party.size() && i < 4; ++i) {
    MapToken t;
    t.id = "dg-pj-" + std::to_string(i + 1);
    t.x = (static_cast<float>(plan.party[i].first) + 0.5f) * px;
    t.y = (static_cast<float>(plan.party[i].second) + 0.5f) * px;
    t.label = "PJ" + std::to_string(i + 1);
    t.color = colors[i];
    d.tokens.push_back(std::move(t));
  }
  for (std::size_t i = 0; i < plan.foes.size(); ++i) {
    MapToken t;
    t.id = "dg-foe-" + std::to_string(i + 1);
    t.x = (static_cast<float>(plan.foes[i].c) + 0.5f) * px;
    t.y = (static_cast<float>(plan.foes[i].r) + 0.5f) * px;
    t.label = plan.foes[i].label;
    t.color = "#c0392b";
    t.hidden = true;
    d.tokens.push_back(std::move(t));
  }
  DungeonSpec saved = spec;
  saved.seed = plan.usedSeed;  // la semilla y el terreno que de verdad produjeron este plano
  saved.cols = plan.workCols;
  saved.rows = plan.workRows;
  d.dungeon = saved.toJson();
  d.dungeon["plan"] = dungeonPlanToJson(plan);  // el plano en sí: es lo que se edita a mano
  return d;
}

}  // namespace dw
