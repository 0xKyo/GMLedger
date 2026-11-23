#include <algorithm>

#include "map/Dungeon.h"

// Edición a mano de un plano de mazmorra (ver Dungeon.h). El plano completo se guarda en el mapa para que lo editado sobreviva.
namespace dw {

namespace {

constexpr const char* kFloorChars = ".pgckdw~r";  // en el orden de DFloor
constexpr const char* kZoneChars = "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
constexpr int kZoneMax = 61;
constexpr int kDx[4] = {0, 1, 0, -1}, kDy[4] = {-1, 0, 1, 0};

char zoneChar(int z) { return z < 0 ? '.' : kZoneChars[std::min(z, kZoneMax)]; }
int zoneFromChar(char ch) {
  if (ch == '.') return -1;
  const char* p = std::char_traits<char>::find(kZoneChars, 62, ch);
  return p ? static_cast<int>(p - kZoneChars) : 0;
}

std::size_t ix(const DungeonPlan& p, int c, int r) { return static_cast<std::size_t>(r * p.cols + c); }
bool inside(const DungeonPlan& p, int c, int r) { return c >= 0 && r >= 0 && c < p.cols && r < p.rows; }

// Puerta de ese lado de la casilla, mirando también desde la casilla de enfrente.
int doorIndex(const DungeonPlan& p, int c, int r, int side) {
  const int nc = c + kDx[side], nr = r + kDy[side];
  for (std::size_t i = 0; i < p.doors.size(); ++i) {
    const DungeonDoor& d = p.doors[i];
    if ((d.c == c && d.r == r && d.side == side) || (d.c == nc && d.r == nr && d.side == (side + 2) % 4)) return static_cast<int>(i);
  }
  return -1;
}

bool wallBetween(const DungeonPlan& p, int c, int r, int side) {
  const int nc = c + kDx[side], nr = r + kDy[side];
  return p.isFloor(c, r) && p.isFloor(nc, nr) && p.zoneAt(c, r) != p.zoneAt(nc, nr);
}

}  // namespace

Json dungeonPlanToJson(const DungeonPlan& plan) {
  std::string floor, zone;
  floor.reserve(plan.floor.size());
  zone.reserve(plan.zone.size());
  for (DFloor f : plan.floor) floor += kFloorChars[static_cast<std::size_t>(f)];
  for (std::int16_t z : plan.zone) zone += zoneChar(z);
  Json j = Json::object({{"cols", plan.cols}, {"rows", plan.rows}, {"floor", floor}, {"zone", zone}});
  Json doors = Json::array(), objs = Json::array();
  for (const DungeonDoor& d : plan.doors) doors.push_back(Json::array({d.c, d.r, d.side, std::string(1, d.kind)}));
  for (const DungeonObj& o : plan.objs) objs.push_back(Json::array({o.c, o.r, o.rot, o.tile}));
  j["doors"] = std::move(doors);
  j["objs"] = std::move(objs);
  return j;
}

DungeonPlan dungeonPlanFromJson(const Json& j) {
  DungeonPlan p;
  if (!j.is_object() || !j.contains("cols") || !j.contains("rows") || !j.contains("floor") || !j["floor"].is_string()) return p;
  p.cols = j["cols"].get<int>();
  p.rows = j["rows"].get<int>();
  const std::string floor = j["floor"].get<std::string>();
  const std::string zone = j.contains("zone") && j["zone"].is_string() ? j["zone"].get<std::string>() : std::string();
  const std::size_t n = static_cast<std::size_t>(std::max(0, p.cols)) * static_cast<std::size_t>(std::max(0, p.rows));
  if (p.cols <= 0 || p.rows <= 0 || floor.size() != n) return p;
  p.floor.resize(n);
  p.zone.assign(n, -1);
  for (std::size_t i = 0; i < n; ++i) {
    const char* f = std::char_traits<char>::find(kFloorChars, 9, floor[i]);
    p.floor[i] = f ? static_cast<DFloor>(f - kFloorChars) : DFloor::Void;
    if (zone.size() == n) p.zone[i] = static_cast<std::int16_t>(zoneFromChar(zone[i]));
    else if (p.floor[i] != DFloor::Void) p.zone[i] = 0;
    if (p.floor[i] == DFloor::Void) p.zone[i] = -1;
  }
  if (j.contains("doors") && j["doors"].is_array())
    for (const Json& d : j["doors"])
      if (d.is_array() && d.size() == 4 && d[3].is_string() && !d[3].get<std::string>().empty())
        p.doors.push_back({d[0].get<int>(), d[1].get<int>(), d[2].get<int>(), d[3].get<std::string>()[0]});
  if (j.contains("objs") && j["objs"].is_array())
    for (const Json& o : j["objs"])
      if (o.is_array() && o.size() == 4 && o[3].is_string()) p.objs.push_back({o[0].get<int>(), o[1].get<int>(), o[2].get<int>(), o[3].get<std::string>()});
  p.ok = true;
  return p;
}

int dungeonNewZone(const DungeonPlan& plan) {
  int top = 0;
  for (std::int16_t z : plan.zone) top = std::max<int>(top, z);
  return std::min(top + 1, kZoneMax);
}

bool dungeonPaintFloor(DungeonPlan& plan, int c, int r, DFloor floor, int zone) {
  if (!inside(plan, c, r) || floor == DFloor::Void) return false;
  const std::size_t i = ix(plan, c, r);
  int z = zone;
  if (z < 0) {
    if (plan.zone[i] >= 0 && plan.floor[i] != DFloor::Void) {
      z = plan.zone[i];  // ya era suelo: conserva su zona
    } else {
      z = 0;
      for (int d = 0; d < 4; ++d) {
        const int zz = plan.zoneAt(c + kDx[d], r + kDy[d]);
        if (zz > 0) {
          z = zz;
          break;
        }
      }
    }
  }
  if (plan.floor[i] == floor && plan.zone[i] == z) return false;
  plan.floor[i] = floor;
  plan.zone[i] = static_cast<std::int16_t>(z);
  dungeonPrune(plan);
  return true;
}

bool dungeonEraseCell(DungeonPlan& plan, int c, int r) {
  if (!inside(plan, c, r) || plan.floor[ix(plan, c, r)] == DFloor::Void) return false;
  plan.floor[ix(plan, c, r)] = DFloor::Void;
  plan.zone[ix(plan, c, r)] = -1;
  dungeonPrune(plan);
  return true;
}

bool dungeonFillFloor(DungeonPlan& plan, int c, int r, DFloor floor) {
  if (!inside(plan, c, r) || floor == DFloor::Void) return false;
  const DFloor from = plan.at(c, r);
  const int zone = plan.zoneAt(c, r);
  if (from == floor || from == DFloor::Void) return false;  // el vacío no tiene límite: no se rellena
  std::vector<std::pair<int, int>> stack{{c, r}};
  std::vector<char> seen(plan.floor.size(), 0);
  seen[ix(plan, c, r)] = 1;
  bool changed = false;
  while (!stack.empty()) {
    const auto [cc, rr] = stack.back();
    stack.pop_back();
    plan.floor[ix(plan, cc, rr)] = floor;
    changed = true;
    for (int d = 0; d < 4; ++d) {
      const int nc = cc + kDx[d], nr = rr + kDy[d];
      if (!inside(plan, nc, nr) || seen[ix(plan, nc, nr)]) continue;
      if (plan.at(nc, nr) != from || plan.zoneAt(nc, nr) != zone) continue;
      seen[ix(plan, nc, nr)] = 1;
      stack.push_back({nc, nr});
    }
  }
  if (changed) dungeonPrune(plan);
  return changed;
}

bool dungeonCycleDoor(DungeonPlan& plan, int c, int r, int side) {
  if (!inside(plan, c, r) || side < 0 || side > 3) return false;
  const int idx = doorIndex(plan, c, r, side);
  static const char order[] = {'c', 'o', 'a', 's'};
  if (idx >= 0) {
    DungeonDoor& d = plan.doors[static_cast<std::size_t>(idx)];
    const char* at = std::char_traits<char>::find(order, 4, d.kind);
    const int k = at ? static_cast<int>(at - order) : 0;
    if (k >= 3) plan.doors.erase(plan.doors.begin() + idx);
    else d.kind = order[k + 1];
    return true;
  }
  if (!wallBetween(plan, c, r, side)) return false;
  plan.doors.push_back({c, r, side, 'c'});
  return true;
}

bool dungeonPlaceObj(DungeonPlan& plan, int c, int r, int rot, const std::string& tile) {
  if (!plan.isFloor(c, r) || tile.empty()) return false;
  rot &= 3;
  for (DungeonObj& o : plan.objs)
    if (o.c == c && o.r == r) {
      if (o.tile == tile && o.rot == rot) return false;
      o.tile = tile;
      o.rot = rot;
      return true;
    }
  plan.objs.push_back({c, r, rot, tile});
  return true;
}

bool dungeonRemoveObjAt(DungeonPlan& plan, int c, int r) {
  const auto before = plan.objs.size();
  plan.objs.erase(std::remove_if(plan.objs.begin(), plan.objs.end(), [&](const DungeonObj& o) { return o.c == c && o.r == r; }), plan.objs.end());
  return plan.objs.size() != before;
}

void dungeonPrune(DungeonPlan& plan) {
  plan.doors.erase(std::remove_if(plan.doors.begin(), plan.doors.end(), [&](const DungeonDoor& d) { return d.side < 0 || d.side > 3 || !wallBetween(plan, d.c, d.r, d.side); }),
                   plan.doors.end());
  plan.objs.erase(std::remove_if(plan.objs.begin(), plan.objs.end(), [&](const DungeonObj& o) { return !plan.isFloor(o.c, o.r); }), plan.objs.end());
}

void dungeonExpand(DungeonPlan& plan, int left, int top, int right, int bottom) {
  left = std::max(0, left);
  top = std::max(0, top);
  right = std::max(0, right);
  bottom = std::max(0, bottom);
  if (left + top + right + bottom == 0) return;
  const int nc = plan.cols + left + right, nr = plan.rows + top + bottom;
  std::vector<DFloor> floor(static_cast<std::size_t>(nc * nr), DFloor::Void);
  std::vector<std::int16_t> zone(static_cast<std::size_t>(nc * nr), -1);
  for (int r = 0; r < plan.rows; ++r)
    for (int c = 0; c < plan.cols; ++c) {
      floor[static_cast<std::size_t>((r + top) * nc + c + left)] = plan.floor[ix(plan, c, r)];
      zone[static_cast<std::size_t>((r + top) * nc + c + left)] = plan.zone[ix(plan, c, r)];
    }
  for (DungeonDoor& d : plan.doors) {
    d.c += left;
    d.r += top;
  }
  for (DungeonObj& o : plan.objs) {
    o.c += left;
    o.r += top;
  }
  for (DungeonRoom& rm : plan.rooms) {
    rm.x += left;
    rm.y += top;
  }
  for (DungeonFoe& f : plan.foes) {
    f.c += left;
    f.r += top;
  }
  for (auto& p : plan.party) {
    p.first += left;
    p.second += top;
  }
  plan.floor = std::move(floor);
  plan.zone = std::move(zone);
  plan.cols = nc;
  plan.rows = nr;
}

}  // namespace dw
