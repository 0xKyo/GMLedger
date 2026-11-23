#include <doctest/doctest.h>

#include "map/Dungeon.h"
#include "map/MapDoc.h"

using namespace dw;

TEST_CASE("dungeon: el plano es determinista y conecta todas las salas") {
  DungeonSpec s = randomDungeonSpec("Prueba", "stone", 7, 8);
  const DungeonPlan a = generateDungeon(s), b = generateDungeon(s);
  REQUIRE(a.ok);
  CHECK(a.cols == b.cols);
  CHECK(a.floor == b.floor);
  CHECK(a.objs.size() == b.objs.size());
  CHECK(a.rooms.size() == 8);
  // cada sala tiene al menos una puerta
  for (std::size_t i = 0; i < a.rooms.size(); ++i) {
    int doors = 0;
    for (const auto& d : a.doors)
      if (a.zoneAt(d.c, d.r) == static_cast<int>(i) + 1) ++doors;
    CHECK(doors >= 1);
  }
  // todo es alcanzable desde la primera sala
  std::vector<char> seen(a.floor.size(), 0);
  std::vector<std::pair<int, int>> q{{a.rooms[0].x, a.rooms[0].y}};
  seen[static_cast<std::size_t>(a.rooms[0].y * a.cols + a.rooms[0].x)] = 1;
  while (!q.empty()) {
    const auto [c, r] = q.back();
    q.pop_back();
    for (int d = 0; d < 4; ++d) {
      const int nc = c + (d == 1) - (d == 3), nr = r + (d == 2) - (d == 0);
      if (!a.isFloor(nc, nr) || seen[static_cast<std::size_t>(nr * a.cols + nc)]) continue;
      seen[static_cast<std::size_t>(nr * a.cols + nc)] = 1;
      q.push_back({nc, nr});
    }
  }
  for (std::size_t i = 0; i < a.floor.size(); ++i) CHECK((a.floor[i] == DFloor::Void) == !seen[i]);
}

TEST_CASE("dungeon: el mapa guarda la descripción y se puede regenerar igual") {
  DungeonSpec s = randomDungeonSpec("Otra", "mine", 3, 6);
  const DungeonPlan p = generateDungeon(s);
  REQUIRE(p.ok);
  const MapDoc doc = dungeonMapDoc(s, p, "assets/x.png");
  CHECK(doc.pins.size() == 6);
  CHECK(doc.imageW == p.cols * kDungeonCellPx);
  const MapDoc back = MapDoc::fromJson(doc.toJson());
  CHECK(back.dungeon == doc.dungeon);
  const DungeonPlan again = generateDungeon(DungeonSpec::fromJson(back.dungeon));
  CHECK(again.floor == p.floor);
}

TEST_CASE("dungeon: el plano se guarda y se recupera igual (JSON)") {
  const DungeonPlan p = generateDungeon(randomDungeonSpec("Json", "crypt", 11, 6));
  REQUIRE(p.ok);
  const DungeonPlan q = dungeonPlanFromJson(dungeonPlanToJson(p));
  REQUIRE(q.ok);
  CHECK(q.cols == p.cols);
  CHECK(q.floor == p.floor);
  CHECK(q.zone == p.zone);
  CHECK(q.doors.size() == p.doors.size());
  CHECK(q.objs.size() == p.objs.size());
  CHECK(!dungeonPlanFromJson(Json::object()).ok);
}

TEST_CASE("dungeon: editar suelos, puertas y objetos a mano") {
  DungeonPlan p;
  p.cols = 8;
  p.rows = 6;
  p.floor.assign(48, DFloor::Void);
  p.zone.assign(48, -1);
  p.ok = true;
  // dos habitaciones contiguas: la segunda pide una zona nueva y queda con muro hacia la primera
  CHECK(dungeonPaintFloor(p, 1, 1, DFloor::Plain, 1));
  CHECK(dungeonPaintFloor(p, 2, 1, DFloor::Plain));  // toma la zona de la vecina
  CHECK(p.zoneAt(2, 1) == 1);
  const int z = dungeonNewZone(p);
  CHECK(z == 2);
  CHECK(dungeonPaintFloor(p, 3, 1, DFloor::Wood, z));
  CHECK(!dungeonPaintFloor(p, 3, 1, DFloor::Wood, z));  // sin cambios
  // puerta: solo entre zonas distintas, y rota entre los tipos hasta desaparecer
  CHECK(!dungeonCycleDoor(p, 1, 1, 0));  // hacia el vacío
  CHECK(!dungeonCycleDoor(p, 1, 1, 1));  // misma zona
  CHECK(dungeonCycleDoor(p, 2, 1, 1));
  CHECK(p.doors.size() == 1);
  CHECK(p.doors[0].kind == 'c');
  CHECK(dungeonCycleDoor(p, 3, 1, 3));  // el mismo borde, visto desde el otro lado
  CHECK(p.doors[0].kind == 'o');
  CHECK(dungeonCycleDoor(p, 2, 1, 1));  // vano
  CHECK(dungeonCycleDoor(p, 2, 1, 1));  // secreta
  CHECK(p.doors[0].kind == 's');
  CHECK(dungeonCycleDoor(p, 2, 1, 1));  // sin puerta
  CHECK(p.doors.empty());
  // objetos: uno por casilla, solo sobre suelo
  CHECK(!dungeonPlaceObj(p, 5, 5, 0, "barrel"));
  CHECK(dungeonPlaceObj(p, 1, 1, 0, "barrel"));
  CHECK(dungeonPlaceObj(p, 1, 1, 1, "chest"));
  CHECK(p.objs.size() == 1);
  // borrar el suelo se lleva el objeto y las puertas
  CHECK(dungeonCycleDoor(p, 2, 1, 1));
  CHECK(dungeonEraseCell(p, 3, 1));
  CHECK(p.doors.empty());
  CHECK(dungeonEraseCell(p, 1, 1));
  CHECK(p.objs.empty());
  // rellenar una región y ampliar el plano
  CHECK(dungeonPaintFloor(p, 4, 4, DFloor::Plain, 0));
  CHECK(dungeonPaintFloor(p, 5, 4, DFloor::Plain, 0));
  CHECK(dungeonFillFloor(p, 4, 4, DFloor::Grass));
  CHECK(p.at(5, 4) == DFloor::Grass);
  dungeonExpand(p, 2, 1, 0, 3);
  CHECK(p.cols == 10);
  CHECK(p.rows == 10);
  CHECK(p.at(6, 5) == DFloor::Grass);
  CHECK(p.floor.size() == 100);
}
