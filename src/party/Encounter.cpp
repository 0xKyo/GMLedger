#include "party/Encounter.h"

#include <algorithm>
#include <random>

namespace dw {

namespace {
template <class T>
T get(const Json& j, const char* key, T def) {
  if (!j.is_object() || !j.contains(key)) return def;
  try {
    return j[key].get<T>();
  } catch (...) {
    return def;
  }
}
}  // namespace

void Encounter::sortByInitiative() {
  std::string activeId;
  if (active >= 0 && active < static_cast<int>(combatants.size())) activeId = combatants[active].id;
  std::stable_sort(combatants.begin(), combatants.end(),
                   [](const Combatant& a, const Combatant& b) { return a.init > b.init; });
  active = 0;
  for (std::size_t i = 0; i < combatants.size(); ++i)
    if (combatants[i].id == activeId) active = static_cast<int>(i);
}

void Encounter::nextTurn() {
  if (combatants.empty()) return;
  ++active;
  if (active >= static_cast<int>(combatants.size())) {
    active = 0;
    ++round;
  }
}

void Encounter::prevTurn() {
  if (combatants.empty()) return;
  --active;
  if (active < 0) {
    active = static_cast<int>(combatants.size()) - 1;
    if (round > 1) --round;
  }
}

void Encounter::rollAll(unsigned seed) {
  std::mt19937 rng(seed ? seed : std::random_device{}());
  std::uniform_int_distribution<int> d20(1, 20);
  for (auto& c : combatants) c.init = d20(rng) + c.initBonus;
  sortByInitiative();
  active = 0;
  round = 1;
}

std::string Encounter::newCombatantId() const {
  for (int n = 1;; ++n) {
    const std::string id = "c" + std::to_string(n);
    const bool used = std::any_of(combatants.begin(), combatants.end(), [&](const Combatant& c) { return c.id == id; });
    if (!used) return id;
  }
}

Json Encounter::toJson() const {
  Json j = Json::object();
  j["format"] = 1;
  j["name"] = name;
  j["round"] = round;
  j["active"] = active;
  Json list = Json::array();
  for (const auto& c : combatants) {
    Json o = Json::object({{"id", c.id}, {"name", c.name}, {"init", c.init}, {"hp", c.hp}, {"hp_max", c.hpMax},
                           {"ac", c.ac}, {"init_bonus", c.initBonus}, {"pc", c.isPc}});
    if (!c.entity.empty()) o["entity"] = c.entity;
    if (!c.conditions.empty()) o["conditions"] = c.conditions;
    list.push_back(std::move(o));
  }
  j["combatants"] = std::move(list);
  return j;
}

Encounter Encounter::fromJson(const Json& j) {
  Encounter e;
  e.name = get<std::string>(j, "name", "Encuentro");
  e.round = get<int>(j, "round", 1);
  e.active = get<int>(j, "active", 0);
  if (j.is_object() && j.contains("combatants") && j["combatants"].is_array())
    for (const auto& o : j["combatants"]) {
      Combatant c;
      c.id = get<std::string>(o, "id", "");
      c.entity = get<std::string>(o, "entity", "");
      c.name = get<std::string>(o, "name", "");
      c.init = get<int>(o, "init", 0);
      c.hp = get<int>(o, "hp", 0);
      c.hpMax = get<int>(o, "hp_max", 0);
      c.ac = get<int>(o, "ac", 10);
      c.initBonus = get<int>(o, "init_bonus", 0);
      c.isPc = get<bool>(o, "pc", false);
      if (o.contains("conditions") && o["conditions"].is_array())
        for (const auto& s : o["conditions"])
          if (s.is_string()) c.conditions.push_back(s.get<std::string>());
      e.combatants.push_back(std::move(c));
    }
  if (e.active < 0 || e.active >= static_cast<int>(e.combatants.size())) e.active = 0;
  return e;
}

}  // namespace dw
