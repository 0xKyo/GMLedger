#pragma once
#include <string>
#include <vector>

#include "core/Json.h"

namespace dw {

struct Combatant {
  std::string id;      // único dentro del encuentro
  std::string entity;  // id de la entidad (pc / monster); vacío = combatiente ad hoc
  std::string name;
  int init = 0;
  int hp = 0, hpMax = 0, ac = 10;
  int initBonus = 0;
  std::vector<std::string> conditions;
  bool isPc = false;
  bool operator==(const Combatant&) const = default;
};

// Estado de un combate (texto plano: party/encounters/<nombre>.json)
struct Encounter {
  std::string name = "Encuentro";
  int round = 1;
  int active = 0;  // índice del combatiente con el turno
  std::vector<Combatant> combatants;

  void sortByInitiative();           // mayor iniciativa primero; estable
  void nextTurn();                   // avanza y suma ronda al volver al primero
  void prevTurn();
  void rollAll(unsigned seed = 0);   // d20 + bonus para todos (seed 0 = aleatorio)
  std::string newCombatantId() const;

  Json toJson() const;
  static Encounter fromJson(const Json& j);
};

}  // namespace dw
