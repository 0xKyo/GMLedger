#include "core/NpcGen.h"

#include <algorithm>
#include <cmath>

namespace dw {

std::uint64_t NpcRng::next() {
  std::uint64_t z = (s += 0x9E3779B97F4A7C15ull);
  z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
  z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
  return z ^ (z >> 31);
}
int NpcRng::below(int n) { return n <= 1 ? 0 : static_cast<int>(next() % static_cast<std::uint64_t>(n)); }
bool NpcRng::chance(int percent) { return below(100) < percent; }

namespace {

struct P {
  const char* es;
  const char* en;
};

template <class T, std::size_t N>
const T& pick(NpcRng& r, const T (&a)[N]) {
  return a[static_cast<std::size_t>(r.below(static_cast<int>(N)))];
}
template <class T>
const T& pickv(NpcRng& r, const std::vector<T>& a) {
  return a[static_cast<std::size_t>(r.below(static_cast<int>(a.size())))];
}

std::string capital(std::string s) {
  if (s.empty()) return s;
  // primera letra, con las vocales acentuadas más comunes en minúscula (UTF-8 de 2 bytes)
  if (static_cast<unsigned char>(s[0]) == 0xC3 && s.size() > 1) {
    const unsigned char c = static_cast<unsigned char>(s[1]);
    if (c >= 0xA0 && c <= 0xBE && c != 0xB7) s[1] = static_cast<char>(c - 0x20);
    return s;
  }
  if (s[0] >= 'a' && s[0] <= 'z') s[0] = static_cast<char>(s[0] - 32);
  return s;
}

// ------------------------------------------------------------------------------------------ razas, edades, reinos

const std::vector<std::string> kRaces = {"humano", "enano", "elfo", "mediano", "gnomo", "orco", "sangre infernal"};
const std::vector<std::string> kAges = {"joven", "adulto", "maduro", "anciano"};
const std::vector<std::string> kRealms = {"Marea", "Forja", "Podredumbre", "Sombra", "Oro"};

struct RaceInfo {
  const char* id;
  const char* en;
  double lifespan;  // multiplicador de la edad humana
  int weight;       // frecuencia
};
constexpr RaceInfo kRaceInfo[] = {{"humano", "human", 1.0, 40},  {"enano", "dwarf", 2.6, 14}, {"elfo", "elf", 5.0, 9},
                                  {"mediano", "halfling", 1.4, 12}, {"gnomo", "gnome", 3.2, 7},  {"orco", "orc", 0.8, 10},
                                  {"sangre infernal", "tiefling with small horns and dark eyes", 1.1, 8}};
const RaceInfo& raceInfo(const std::string& id) {
  for (const auto& r : kRaceInfo)
    if (id == r.id) return r;
  return kRaceInfo[0];
}
std::string randomRace(NpcRng& r) {
  int total = 0;
  for (const auto& i : kRaceInfo) total += i.weight;
  int x = r.below(total);
  for (const auto& i : kRaceInfo) {
    x -= i.weight;
    if (x < 0) return i.id;
  }
  return "humano";
}

// ------------------------------------------------------------------------------------------ nombres

constexpr const char* kHumanMale[] = {"Tomás", "Rufus", "Eliseo", "Anselmo", "Bartolo", "Casimiro", "Dámaso", "Ezequiel", "Fidel", "Gaspar", "Hilario",
                                                    "Ignacio", "Jacinto", "Lorenzo", "Mateo", "Nicanor", "Octavio", "Pascual", "Quirino", "Ramiro", "Silvestre",
                                                    "Teodor", "Ulises", "Venancio", "Wenceslao", "Zacarías", "Abelardo", "Baltasar", "Cirilo", "Domingo", "Edmundo",
                                                    "Florián", "Gerardo", "Honorio", "Isidro", "Julián", "Leandro", "Marcelo", "Néstor", "Olegario", "Paco", "Remigio",
                                                    "Sixto", "Tadeo"};
constexpr const char* kHumanFemale[] = {"Lucía", "Aurelia", "Brígida", "Clara", "Dolores", "Elvira", "Felisa", "Gertrudis", "Hortensia", "Inés", "Jimena",
                                                      "Leocadia", "Marta", "Nuria", "Olalla", "Pía", "Rosalía", "Sabina", "Tecla", "Úrsula", "Violeta", "Ximena",
                                                      "Zoraida", "Amparo", "Berta", "Candelaria", "Dorotea", "Esperanza", "Fabiola", "Griselda", "Hilda", "Irene",
                                                      "Justa", "Leonor", "Mercedes", "Nieves", "Obdulia", "Petra", "Remedios", "Soledad", "Tomasa", "Valeria", "Yara", "Zulema"};
constexpr const char* kHumanSurname[] = {"Pelusa", "Carbón", "Cáscara", "Pliego", "Tasaviva", "Dulzura", "Brote", "Ceniza", "Cuatrodedos", "Remache",
                                                       "Candil", "Garabato", "Mondadientes", "Sal", "Corcho", "Zapatilla", "Barril", "Cerrojo", "Mielga", "Tintero",
                                                       "Pedernal", "Madroño", "Cuervo", "Lanzadera", "Aguja", "Tizne", "Hojarasca", "Campanilla", "Escoba", "Trigal",
                                                       "Almirez", "Bellota", "Cascabel", "Dosdedos", "Espuela", "Fogón", "Granizo", "Hilván", "Jarrete", "Ladrillo",
                                                       "Mordisco", "Nudo", "Ortiga", "Pimienta", "Rescoldo", "Sombra", "Telar", "Zurcido"};

const char* kDwarfStart[] = {"Bor", "Dur", "Gor", "Grim", "Kol", "Thor", "Brûn", "Dûr", "Skar", "Hak", "Ulf", "Rag", "Bald", "Tark", "Mor", "Brand"};
const char* kDwarfMid[] = {"a", "i", "o", "u", "ûn", "ar", "em"};
const char* kDwarfEndM[] = {"gar", "grim", "kûn", "dur", "mund", "rik", "ulf", "bek", "dak"};
const char* kDwarfEndF[] = {"hild", "dis", "run", "vi", "ga", "lind", "thra", "bera"};
const char* kElfStart[] = {"Ael", "Ith", "Lir", "Sael", "Vae", "Elen", "Cael", "Nim", "Tha", "Yl", "Oru", "Fae", "Ila", "Mae", "Sil", "Aur"};
const char* kElfEndM[] = {"anor", "ithil", "eron", "ael", "orn", "iel", "wen", "las", "dir"};
const char* kElfEndF[] = {"ithe", "ara", "ielle", "ywen", "ana", "eth", "isse", "elia", "ae"};
const char* kOrcStart[] = {"Gru", "Zug", "Mok", "Throk", "Urg", "Bag", "Sha", "Gor", "Naz", "Rok", "Dra", "Kru", "Ogg", "Ur", "Gash", "Mug"};
const char* kOrcEndM[] = {"gash", "mak", "zuk", "dak", "thar", "nok", "gul", "bol"};
const char* kOrcEndF[] = {"ka", "sha", "ga", "ra", "uz", "gra", "nak", "vi"};
const char* kHalfFirst[] = {"Pip", "Tobi", "Bruno", "Nelly", "Wil", "Rosita", "Fendi", "Lula", "Perico", "Mili", "Dani", "Cora", "Tuco", "Bibi", "Ñoño", "Tilda"};
const char* kHalfFamily[] = {"Pandorga", "Buñuelo", "Camomila", "Cebolleta", "Miga", "Tarro", "Mermelada", "Pasita", "Calabaza", "Zurrón", "Garbanzo", "Cardamomo"};
const char* kGnomeStart[] = {"Fizz", "Nim", "Pok", "Zib", "Tink", "Quin", "Wib", "Lop", "Gim", "Dib", "Rizz", "Opi", "Nuk", "Ziga", "Pim", "Fen"};
const char* kGnomeEnd[] = {"wick", "ble", "gle", "zap", "sprocket", "nook", "fiddle", "bop", "toggle", "cog"};
const char* kInfernalStart[] = {"Mal", "Zar", "Vex", "Cass", "Mor", "Ash", "Ner", "Kai", "Lil", "Bel", "Sar", "Ruth", "Dae", "Iz", "Mer", "Ves"};
const char* kInfernalEnd[] = {"akai", "eth", "ira", "oth", "ius", "ael", "ine", "ax", "ys", "ora"};

template <class T, std::size_t N>
const char* pc(NpcRng& r, const T (&a)[N]) {
  return a[static_cast<std::size_t>(r.below(static_cast<int>(N)))];
}

std::string makeName(NpcRng& r, const std::string& race, const std::string& sex) {
  const bool f = sex == "mujer";
  std::string n;
  if (race == "humano") {
    n = f ? pick(r, kHumanFemale) : pick(r, kHumanMale);
    const int k = r.below(100);
    if (k < 55) n += std::string(" ") + pick(r, kHumanSurname);                                        // «Tomás Pelusa»
    else if (k < 75) n += std::string(f ? " la " : " el ") + pick(r, kHumanSurname);                  // «Siv la Remachadora» (apodo)
    else if (k < 85) n = std::string(f ? "Hermana " : "Hermano ") + pick(r, kHumanSurname);           // oficio religioso
    else if (k < 92) n = std::string(f ? "Doña " : "Don ") + n;
    return n;
  }
  if (race == "enano") {
    n = std::string(pc(r, kDwarfStart)) + (r.chance(35) ? pc(r, kDwarfMid) : "") + (f ? pc(r, kDwarfEndF) : pc(r, kDwarfEndM));
    if (r.chance(45)) n += std::string(" ") + pick(r, kHumanSurname);
    return n;
  }
  if (race == "elfo") {
    n = std::string(pc(r, kElfStart)) + (f ? pc(r, kElfEndF) : pc(r, kElfEndM));
    if (r.chance(30)) n += std::string(" ") + pick(r, kHumanSurname);
    return n;
  }
  if (race == "orco") {
    n = std::string(pc(r, kOrcStart)) + (f ? pc(r, kOrcEndF) : pc(r, kOrcEndM));
    if (r.chance(35)) n += std::string(" ") + pick(r, kHumanSurname);
    return n;
  }
  if (race == "mediano") return std::string(pc(r, kHalfFirst)) + " " + pc(r, kHalfFamily);
  if (race == "gnomo") return std::string(pc(r, kGnomeStart)) + pc(r, kGnomeEnd) + (r.chance(30) ? std::string(" ") + pick(r, kHumanSurname) : "");
  n = std::string(pc(r, kInfernalStart)) + pc(r, kInfernalEnd);  // sangre infernal
  if (r.chance(40)) n += std::string(" ") + pick(r, kHumanSurname);
  return n;
}

// ------------------------------------------------------------------------------------------ oficios

constexpr P kRolesGeneral[] = {
    {"tabernero", "tavern keeper"}, {"herrera", "blacksmith"}, {"mercader ambulante", "traveling merchant"}, {"guardia de la puerta", "gate guard"},
    {"curandera", "village healer"}, {"escriba", "scribe"}, {"cazador", "hunter"}, {"campesina", "farmer"}, {"posadera", "innkeeper"},
    {"mensajero", "courier"}, {"sacerdote de aldea", "village priest"}, {"contrabandista", "smuggler"}, {"cartógrafa", "mapmaker"}, {"panadero", "baker"},
    {"cantor ambulante", "traveling singer"}, {"mercenaria", "mercenary"}, {"mendigo", "beggar"}, {"alquimista", "alchemist"}, {"constructor", "builder"},
    {"pastora", "shepherd"}, {"boticaria", "apothecary"}, {"carretero", "wagon driver"}, {"vigía", "lookout"}, {"alguacil", "bailiff"}};
constexpr P kRolesMarea[] = {{"estibador", "dock worker"}, {"cobrador de deudas", "debt collector"}, {"capitán de barcaza", "barge captain"},
                                           {"notario de la Marea", "tide notary"}, {"pescadora", "fisher"}, {"corredor de la Bolsa de Mareas", "tide-exchange broker"},
                                           {"farero", "lighthouse keeper"}, {"usurero", "moneylender"}, {"marinera", "sailor"}};
constexpr P kRolesForja[] = {{"capataz de horno", "furnace foreman"}, {"minera", "miner"}, {"apagador", "forge snuffer"}, {"remachadora", "riveter"},
                                           {"duelista de las Arenas", "arena duelist"}, {"fundidor", "smelter"}, {"herrero jubilado", "retired smith"},
                                           {"vigilante de turno", "shift watchman"}, {"aprendiza de forja", "forge apprentice"}};
constexpr P kRolesPodredumbre[] = {{"podador", "pruner"}, {"cocinero de la Mesa", "table cook"}, {"herborista", "herbalist"}, {"sepulturera", "gravedigger"},
                                                 {"granjero del Brote", "sprout farmer"}, {"anfitrión de banquetes", "banquet host"}, {"recolector de hongos", "mushroom gatherer"},
                                                 {"panadera del hambre", "hunger baker"}, {"cuidadora de huertos", "orchard keeper"}};
constexpr P kRolesSombra[] = {{"archivista", "archivist"}, {"notario callado", "silent notary"}, {"espía", "spy"}, {"delatora", "informant"},
                                            {"copista de archivos", "record copyist"}, {"guardián de puerta", "door warden"}, {"confesor", "confessor"},
                                            {"carcelera", "jailer"}, {"cartero de secretos", "secret courier"}};
constexpr P kRolesOro[] = {{"diezmero", "tithe collector"}, {"peregrina", "pilgrim"}, {"fundidor de alabanza", "praise smelter"}, {"monaguillo", "altar boy"},
                                         {"orfebre", "goldsmith"}, {"cantora del coro", "choir singer"}, {"tesorero del culto", "cult treasurer"},
                                         {"limosnera", "almoner"}, {"sacristán", "sexton"}};

const P& pickRole(NpcRng& r, const std::string& realm) {
  if (!realm.empty() && r.chance(70)) {
    if (realm == "Marea") return pick(r, kRolesMarea);
    if (realm == "Forja") return pick(r, kRolesForja);
    if (realm == "Podredumbre") return pick(r, kRolesPodredumbre);
    if (realm == "Sombra") return pick(r, kRolesSombra);
    if (realm == "Oro") return pick(r, kRolesOro);
  }
  return pick(r, kRolesGeneral);
}

// ------------------------------------------------------------------------------------------ aspecto

constexpr P kPhysical[] = {
    {"una cicatriz que le cruza la ceja", "a scar across one eyebrow"},
    {"un ojo de cada color", "mismatched eyes"},
    {"dos dedos de menos en la mano izquierda", "two missing fingers on the left hand"},
    {"una nariz rota varias veces", "a much-broken nose"},
    {"el pelo blanco de golpe, como si hubiera visto algo", "hair gone suddenly white"},
    {"una sonrisa con un diente de oro", "a gold tooth in a wide smile"},
    {"unas manos enormes llenas de callos", "huge calloused hands"},
    {"una calva brillante con un tatuaje en la coronilla", "a shaved head with a tattoo on the crown"},
    {"una barba trenzada con cuentas", "a braided beard with beads"},
    {"unas cejas pobladísimas que hablan solas", "enormous expressive eyebrows"},
    {"una cojera marcada", "a pronounced limp"},
    {"la piel cubierta de pecas y quemaduras de sol", "freckled, sunburnt skin"},
    {"unos ojos muy claros que casi no parpadean", "pale unblinking eyes"},
    {"una joroba leve de tanto cargar peso", "a slight stoop from carrying heavy loads"},
    {"un cuerpo larguísimo y flaco, como una escoba", "a very tall, thin build"},
    {"una estatura mínima y una voz que llena la sala", "very short stature"},
    {"una cara redonda y colorada, siempre sudada", "a round, red, sweaty face"},
    {"una trenza larguísima que casi toca el suelo", "a braid reaching nearly to the floor"},
    {"una oreja mordida", "a bitten ear"},
    {"unas ojeras profundas de quien no duerme", "deep sleepless eye bags"},
    {"una marca de quemadura en el cuello", "a burn mark on the neck"},
    {"una mirada que se desvía hacia un lado al hablar", "a gaze that drifts sideways"},
    {"unos hombros anchísimos y un cuello de toro", "broad shoulders and a bull neck"},
    {"un tatuaje de números en la muñeca", "a tattooed number on the wrist"},
    {"unos dientes torcidos y una risa contagiosa", "crooked teeth and a contagious grin"},
    {"las manos manchadas de tinta hasta los codos", "ink-stained hands up to the elbows"},
    {"una melena enmarañada con una pluma enredada", "wild tangled hair with a feather caught in it"},
    {"una elegancia incómoda, como de ropa prestada", "stiff, borrowed-clothes elegance"},
    {"una palidez de cera y unos labios muy rojos", "waxy pallor and very red lips"},
    {"un ojo lechoso que mira a ninguna parte", "one milky blind eye"},
    {"unas patillas enormes y un bigote engominado", "huge sideburns and a waxed moustache"},
    {"unas uñas largas y cuidadas, absurdas en ese oficio", "long, carefully kept nails"},
    {"el rostro curtido como cuero viejo", "a face weathered like old leather"},
    {"un lunar enorme con tres pelos", "a large mole with three hairs"},
    {"unos brazos finísimos y unos pies enormes", "thin arms and enormous feet"},
    {"la cabeza siempre ladeada, como escuchando", "a head always cocked as if listening"},
    {"una quemadura que le deja medio rostro liso y brillante", "half the face smooth with an old burn"},
    {"unos dedos temblorosos que no puede quietar", "trembling fingers"},
    {"una mirada serena fuera de lugar", "an eerily serene gaze"},
    {"una espalda recta como una vara y los ojos bajos", "a ramrod back and downcast eyes"},
};

constexpr P kClothing[] = {
    {"un delantal chamuscado", "a scorched apron"},
    {"una capa remendada con parches de colores", "a patchwork cloak"},
    {"un sombrero de ala ancha con una pluma torcida", "a wide hat with a crooked feather"},
    {"una bufanda que nunca se quita, haga el calor que haga", "a scarf never taken off"},
    {"botas enormes llenas de barro seco", "huge muddy boots"},
    {"un abrigo de piel que le queda grande", "an oversized fur coat"},
    {"una túnica gris impecable, sin una arruga", "an immaculate grey tunic"},
    {"un chaleco lleno de bolsillos que tintinean", "a vest full of clinking pockets"},
    {"unas gafas gruesas atadas con un cordel", "thick spectacles tied with string"},
    {"un manojo de llaves en el cinturón que suena a cada paso", "a ring of jingling keys"},
    {"un colgante con un diente de animal", "a pendant made from an animal tooth"},
    {"una cadena con un candado cerrado al cuello", "a closed padlock on a chain at the neck"},
    {"un guante solo, de cuero negro", "a single black leather glove"},
    {"una capucha ceñida que apenas deja ver la cara", "a tight hood hiding the face"},
    {"un morral lleno de cartas selladas", "a satchel of sealed letters"},
    {"un bastón tallado con muescas, una por cada cuenta saldada", "a notched walking stick"},
    {"ropa elegante pero manchada de vino", "fine clothes stained with wine"},
    {"un cinturón con cuchillos de cocina", "a belt of kitchen knives"},
    {"una pequeña campana atada a la muñeca", "a small bell tied to the wrist"},
    {"un pañuelo rojo anudado al cuello", "a red kerchief at the neck"},
    {"anillos de latón en todos los dedos", "brass rings on every finger"},
    {"un mandil lleno de manchas de colores", "a multicolored stained smock"},
    {"una armadura de cuero que cruje al moverse", "creaking leather armor"},
    {"un reloj de bolsillo que nunca da la hora correcta", "a pocket watch that is always wrong"},
    {"un hacha corta colgada a la espalda", "a short axe slung on the back"},
    {"unas alforjas de las que asoma un ave dormida", "saddlebags with a sleeping bird peeking out"},
    {"un tintero y una pluma siempre en la mano", "an inkpot and quill always in hand"},
    {"un farol que lleva encendido a plena luz del día", "a lantern lit in full daylight"},
    {"una cuchara de madera atada al cinturón", "a wooden spoon at the belt"},
    {"una bolsa de monedas que aprieta contra el pecho", "a coin purse clutched to the chest"},
    {"un chal bordado con símbolos que nadie reconoce", "a shawl embroidered with unknown symbols"},
    {"un cuaderno lleno de dibujos de gente que conoce", "a notebook of sketches of people they know"},
    {"una pipa apagada que muerde sin encender", "an unlit pipe clenched in the teeth"},
    {"un broche de hierro con forma de mano", "an iron hand-shaped brooch"},
};

constexpr const char* kGesture[] = {
    "Se cruza de brazos cuando miente.",         "Nunca mira a los ojos, siempre a las manos.", "Se toca la oreja antes de responder.",
    "Cuenta cosas con los dedos aunque no haga falta.", "Se ríe antes de terminar sus propios chistes.", "Mira por encima del hombro cada pocos segundos.",
    "Da golpecitos con un dedo en cualquier superficie.", "Se pasa la lengua por los labios cuando hay dinero cerca.", "Hace una pequeña reverencia a todo el mundo, incluso a los niños.",
    "Se queda quieto como una estatua cuando escucha.", "Se retuerce un mechón de pelo mientras piensa.", "Suspira hondo antes de cada frase.",
    "Guiña un ojo sin darse cuenta.",             "Se santigua rápido cada vez que oye un nombre propio.", "Se acerca demasiado al hablar.",
    "Mantiene siempre una mesa o una pared a su espalda.", "Siempre está masticando algo.",           "Mira al cielo antes de dar una mala noticia.",
    "Se sacude el polvo de la ropa sin parar.",   "Silba bajito una melodía triste.",          "Ofrece algo de comer a quien se le acerque.",
    "Juega con una moneda entre los nudillos.",   "Se ajusta la ropa como si fuera a hacer un discurso.", "Apoya la mano en el arma sin querer.",
    "Habla con las manos y tira cosas al hacerlo.", "Se frota la nuca cuando está nervioso.",   "Parpadea muy despacio.",
    "Te llama por un nombre equivocado y no se corrige."};

// ------------------------------------------------------------------------------------------ voz

constexpr const char* kVoice[] = {
    "voz grave y pausada, como quien pesa cada palabra",    "voz aguda y rápida, siempre con prisa",
    "susurra casi todo, y obliga a acercarse",              "habla a gritos aunque estés a medio metro",
    "voz cantarina, como si todo fuera una canción",        "voz ronca de tabaco y de humo",
    "habla despacio, arrastrando las vocales",              "voz monótona, sin ninguna emoción",
    "se traba al empezar y luego suelta todo de golpe",     "voz suave y dulce, que no combina con lo que dice",
    "habla entre dientes, apenas se le entiende",           "voz nasal y chillona",
    "habla muy formal, como en un tribunal",                "voz cálida de abuela que te quiere engordar",
    "voz cortante, frases de tres palabras",                "habla con un fuerte acento de puerto",
    "voz temblorosa, como a punto de llorar",               "habla como si recitara un sermón",
    "habla en voz baja pero firme, nunca se repite",        "habla muy rápido y se corta a sí misma",
    "voz de pito cuando se enfada",                         "habla riéndose entre palabras",
    "habla con muchas pausas largas e incómodas",           "voz profunda que retumba en el pecho"};

constexpr const char* kTic[] = {
    "termina muchas frases con una pregunta",               "habla de sí mismo en tercera persona",
    "mezcla refranes y los cambia a su manera",             "repite la última palabra de lo que le dicen",
    "usa diminutivos para todo, hasta para las amenazas",   "cuenta cada anécdota desde el principio del mundo",
    "habla siempre de dinero o de comida",                  "nunca dice «sí» ni «no»: da rodeos",
    "llama «amigo» a todos, también a sus enemigos",        "intercala palabras en un idioma antiguo",
    "se corrige a sí mismo a cada frase",                   "amenaza con cariño y consuela con crueldad",
    "describe todo con comparaciones de su oficio",         "cita a alguien que no existe («como decía mi tío…»)",
    "empieza cada respuesta con un suspiro",                "responde siempre con otra pregunta",
    "jura por cosas absurdas",                              "habla en rimas cuando se emociona",
    "lo cuenta todo, hasta lo que no debería",              "pide perdón a cada rato sin motivo",
    "dice los números en voz alta, como contando",          "habla con muchas metáforas del mar",
    "murmura el final de las frases para sí",               "nunca termina lo que empieza a decir"};

constexpr const char* kCatch[] = {
    "«Qué le vamos a hacer.»",                    "«Eso ya se verá.»",                        "«Por la cuenta que me trae…»",
    "«Todo tiene un precio, también esto.»",      "«No digas que no te lo advertí.»",         "«Que el agua te sea leve.»",
    "«Hoy por ti, mañana por mí.»",               "«A mí nadie me cuenta nada.»",             "«Eso no lo dije yo.»",
    "«Más vale lo malo conocido.»",               "«Mira tú qué cosas.»",                     "«Yo no sé nada, pero escucho.»",
    "«Con el tiempo todo se paga.»",              "«Vamos, vamos, no seas tímido.»",          "«Cada oveja con su pareja.»",
    "«Esto se queda entre nosotros.»",            "«Ahí está el detalle.»",                   "«¿Tú ves lo que yo veo?»",
    "«Dios provee… o alguien más.»",              "«Siempre hay una salida, aunque duela.»",  "«Anda con ojo, que las paredes oyen.»",
    "«No me hagas repetirlo.»",                   "«Tengo mis razones.»",                     "«Eso depende de quién pregunte.»",
    "«Ni lo sueñes.»",                            "«A buen entendedor…»",                     "«Ya lo decía mi madre.»",
    "«Tranquilo, que todo se arregla.»",          "«Algún día te acordarás de esto.»",        "«Ni una palabra a nadie.»"};

// ------------------------------------------------------------------------------------------ personalidad, motivación, defecto, secreto, gancho

constexpr const char* kPersonality[] = {
    "desconfiado",   "generoso",       "cobarde",       "orgulloso",     "curioso",         "sarcástico",     "ingenuo",       "leal hasta la terquedad",
    "chismoso",      "taciturno",      "alegre",        "obsesivo con el orden", "supersticioso", "ambicioso",    "compasivo",     "rencoroso",
    "perezoso",      "valiente sin sentido", "calculador", "nostálgico",    "paranoico",       "bonachón",       "gruñón",        "soñador",
    "pedante",       "temerario",      "devoto",        "mentiroso compulsivo", "tímido",    "terco",          "seductor",      "pragmático",
    "melancólico",   "bromista",       "austero",       "vanidoso",      "protector",       "rebelde",        "servil",        "irónico",
    "metódico",      "impulsivo",      "amable con todos menos con uno", "hospitalario"};

constexpr const char* kMotivation[] = {
    "quiere pagar una deuda que no es suya",                    "busca a alguien que desapareció hace años",
    "sueña con irse de aquí y no volver",                       "protege a su familia de un peligro que no cuenta",
    "quiere ascender, cueste lo que cueste",                    "intenta enmendar un error imperdonable",
    "busca venganza contra quien arruinó su vida",              "quiere que su oficio no se pierda",
    "ahorra para comprar su libertad",                          "quiere ser recordado",
    "necesita dinero con urgencia",                             "quiere que alguien le diga que hizo lo correcto",
    "busca un objeto que perdió o que le robaron",              "quiere que su pueblo prospere",
    "desea en secreto que todo cambie",                         "intenta que nadie sepa lo que hizo",
    "quiere la aprobación de alguien que lo desprecia",         "busca consuelo en la fe, y no lo encuentra",
    "quiere encontrar un buen lugar donde morir en paz",        "colecciona secretos para sentirse a salvo",
    "quiere ver caer a un poderoso",                            "quiere que el próximo invierno sea el último hambriento",
    "busca la manera de salir de un contrato firmado",          "quiere cuidar de un animal o un niño que no es suyo",
    "persigue una fama que nunca llega",                        "quiere probar su inocencia",
    "busca un lugar donde nadie lo conozca",                    "quiere que todos le deban un favor"};

constexpr const char* kFlaw[] = {
    "no soporta que le den órdenes",                    "teme a la oscuridad más de lo que admite",
    "no sabe guardar un secreto",                       "no puede resistirse a una buena apuesta",
    "se cree más listo de lo que es",                   "miente para evitar cualquier conflicto",
    "bebe más de la cuenta cuando está nervioso",       "teme que lo descubran",
    "no perdona nunca una ofensa",                      "se encariña demasiado rápido",
    "no pide ayuda aunque se esté ahogando",            "tiene una avaricia que le nubla el juicio",
    "se paraliza ante la sangre",                       "juzga a la gente por su aspecto",
    "no sabe decir que no",                             "guarda rencor contra una raza o un oficio",
    "es incapaz de admitir un error",                   "huye en cuanto hay problemas",
    "tiene celos de cualquiera que destaque",           "habla demasiado cuando está asustado",
    "confía en cualquiera que lo trate con amabilidad", "necesita ser el centro de atención",
    "teme al fuego, al agua o a las alturas, a elegir", "se deja sobornar por muy poco",
    "no soporta el silencio y llena todo de ruido",     "se obsesiona con los detalles y pierde lo importante"};

constexpr const char* kSecret[] = {
    "vendió información a la Sombra una noche difícil",                  "en realidad no es quien dice ser",
    "debe una fortuna a alguien muy peligroso",                          "tiene un hijo que nadie conoce",
    "robó algo valioso y lo tiene escondido",                            "vio algo que no debía y calla por miedo",
    "es miembro de una sociedad prohibida",                              "perdió la fe hace años y finge",
    "está enfermo y no se lo ha dicho a nadie",                          "escribe cartas a alguien que ya murió",
    "firmó un contrato con una cláusula que ni ha leído",                "esconde a un fugitivo en el sótano",
    "fue otra persona en su juventud, y no de las buenas",               "guarda una llave que no sabe qué abre",
    "conoce el paradero de un objeto buscado por muchos",                "sabe leer, aunque dice que no",
    "tiene una marca que oculta bajo la ropa",                           "dio una falsa declaración que condenó a un inocente",
    "está enamorado de alguien prohibido",                               "sirve a un amo que nadie sospecha",
    "oye voces que le dicen cosas que luego ocurren",                    "mató a alguien y nunca lo han descubierto",
    "es más viejo de lo que parece y no sabe por qué",                   "tiene un tesoro enterrado cerca de aquí",
    "cobra de dos bandos enfrentados",                                   "no recuerda un trozo entero de su vida"};

constexpr const char* kHook[] = {
    "ofrece un trabajo bien pagado que huele a trampa",           "necesita que alguien lleve un paquete sin hacer preguntas",
    "pide ayuda para encontrar a un pariente perdido",            "vende un mapa que quizá sea falso",
    "sabe un rumor útil y lo cambia por un favor",                "quiere contratar protección para un viaje corto",
    "avisa de un peligro en el camino, a cambio de nada… de momento", "pide que se entregue una carta en la ciudad vecina",
    "tiene algo robado y quiere deshacerse de ello",              "ofrece alojamiento a cambio de un servicio delicado",
    "es testigo de un crimen y busca quien lo escuche",           "propone un trato con letra pequeña",
    "reconoce a los personajes de algo que hicieron",             "necesita que alguien convenza a un tercero por él",
    "quiere que se destruya un objeto que guarda hace años",      "pide que alguien acompañe a un niño hasta casa",
    "ofrece información sobre un enemigo, pero con condiciones",  "pide ayuda con una cosecha o un negocio amenazado",
    "quiere comprar el silencio de los personajes",               "invita a una cena de la que ninguno debería salir ofendido",
    "tiene un mensaje de alguien que ya no está",                 "busca a alguien con un talento muy particular",
    "pide que averigüen quién lo está siguiendo",                 "quiere cambiar algo valioso por algo aparentemente inútil",
    "regala algo y espera que se lo devuelvan con creces",        "advierte de que el pueblo no es lo que parece"};

// ------------------------------------------------------------------------------------------ helpers de composición

std::string composeAppearance(NpcRng& r, NpcTraits& t) {
  const P& ph = pick(r, kPhysical);
  const P& cl = pick(r, kClothing);
  t.physicalEn = ph.en;
  t.clothingEn = cl.en;
  return capital(std::string("Tiene ") + ph.es + ". Lleva " + cl.es + ". " + pick(r, kGesture));
}

std::string composeSpeech(NpcRng& r) {
  return capital(std::string(pick(r, kVoice)) + "; " + pick(r, kTic) + ". Muletilla: " + pick(r, kCatch));
}

int ageFor(NpcRng& r, const std::string& band, const std::string& race) {
  int lo = 30, hi = 54;
  if (band == "joven") lo = 16, hi = 29;
  else if (band == "maduro") lo = 55, hi = 69;
  else if (band == "anciano") lo = 70, hi = 89;
  const int human = lo + r.below(hi - lo + 1);
  return std::max(14, static_cast<int>(std::lround(human * raceInfo(race).lifespan)));
}

std::string alignmentFor(NpcRng& r) {
  const int x = r.below(100);
  return x < 33 ? "bueno" : x < 76 ? "neutral" : "malo";
}

std::string lowerFirst(std::string s) {
  if (!s.empty() && s[0] >= 'A' && s[0] <= 'Z') s[0] = static_cast<char>(s[0] + 32);
  return s;
}

}  // namespace

const std::vector<std::string>& npcRaces() { return kRaces; }
const std::vector<std::string>& npcAgeBands() { return kAges; }
const std::vector<std::string>& npcRealms() { return kRealms; }

void rerollNpcPart(NpcTraits& t, NpcPart part, NpcRng& r, const NpcGenOptions& o) {
  switch (part) {
    case NpcPart::Name: t.name = makeName(r, t.race, t.sex); break;
    case NpcPart::Sex: t.sex = o.sex.empty() ? (r.chance(50) ? "mujer" : "hombre") : o.sex; break;
    case NpcPart::Race: t.race = o.race.empty() ? randomRace(r) : o.race; break;
    case NpcPart::Age:
      t.ageBand = o.ageBand.empty() ? kAges[static_cast<std::size_t>(r.below(100) < 25 ? 0 : r.below(100) < 60 ? 1 : r.below(100) < 70 ? 2 : 3)] : o.ageBand;
      t.age = ageFor(r, t.ageBand, t.race);
      break;
    case NpcPart::Role: {
      t.realm = o.realm;
      const P& ro = pickRole(r, o.realm);
      t.role = ro.es;
      t.roleEn = ro.en;
      break;
    }
    case NpcPart::Alignment: t.alignment = o.alignment.empty() ? alignmentFor(r) : o.alignment; break;
    case NpcPart::Appearance: t.appearance = composeAppearance(r, t); break;
    case NpcPart::Speech: t.speech = composeSpeech(r); break;
    case NpcPart::Personality: {
      std::string a = pick(r, kPersonality), b = pick(r, kPersonality);
      while (b == a) b = pick(r, kPersonality);
      t.personality = capital(a + " y " + b);
      break;
    }
    case NpcPart::Motivation: t.motivation = capital(pick(r, kMotivation)); break;
    case NpcPart::Flaw: t.flaw = capital(pick(r, kFlaw)); break;
    case NpcPart::Secret: t.secret = capital(pick(r, kSecret)); break;
    case NpcPart::Hook: t.hook = capital(pick(r, kHook)); break;
  }
}

NpcTraits generateNpc(NpcRng& r, const NpcGenOptions& o) {
  NpcTraits t;
  // el orden importa: la raza y el sexo condicionan el nombre; la raza, la edad
  for (NpcPart p : {NpcPart::Sex, NpcPart::Race, NpcPart::Age, NpcPart::Name, NpcPart::Role, NpcPart::Alignment, NpcPart::Appearance, NpcPart::Speech,
                    NpcPart::Personality, NpcPart::Motivation, NpcPart::Flaw, NpcPart::Secret, NpcPart::Hook})
    rerollNpcPart(t, p, r, o);
  return t;
}

void copyNpcPart(NpcTraits& d, const NpcTraits& s, NpcPart part) {
  switch (part) {
    case NpcPart::Name: d.name = s.name; break;
    case NpcPart::Sex: d.sex = s.sex; break;
    case NpcPart::Race: d.race = s.race; break;
    case NpcPart::Age: d.age = s.age, d.ageBand = s.ageBand; break;
    case NpcPart::Role: d.role = s.role, d.roleEn = s.roleEn, d.realm = s.realm; break;
    case NpcPart::Alignment: d.alignment = s.alignment; break;
    case NpcPart::Appearance: d.appearance = s.appearance, d.physicalEn = s.physicalEn, d.clothingEn = s.clothingEn; break;
    case NpcPart::Speech: d.speech = s.speech; break;
    case NpcPart::Personality: d.personality = s.personality; break;
    case NpcPart::Motivation: d.motivation = s.motivation; break;
    case NpcPart::Flaw: d.flaw = s.flaw; break;
    case NpcPart::Secret: d.secret = s.secret; break;
    case NpcPart::Hook: d.hook = s.hook; break;
  }
}

std::string npcSummary(const NpcTraits& t) { return capital(t.role) + ": " + lowerFirst(t.motivation) + "."; }

std::string npcBody(const NpcTraits& t) {
  std::string b = "# " + t.name + "\n\n";
  b += "*" + capital(t.role) + ", " + t.race + " (" + t.sex + "), " + std::to_string(t.age) + " años.*\n\n";
  b += "**Aspecto:** " + t.appearance + "\n\n";
  b += "**Cómo habla:** " + t.speech + "\n\n";
  b += "**Personalidad:** " + t.personality + ".\n\n";
  b += "**Quiere:** " + t.motivation + ".\n\n";
  b += "**Defecto:** " + t.flaw + ".\n\n";
  b += "**Secreto:** " + t.secret + ".\n\n";
  b += "**Gancho:** " + t.hook + ".\n";
  return b;
}

std::string npcImagePrompt(const NpcTraits& t) {
  const RaceInfo& ri = raceInfo(t.race);
  const char* age = t.ageBand == "joven" ? "young" : t.ageBand == "maduro" ? "middle-aged" : t.ageBand == "anciano" ? "elderly" : "adult";
  const std::string who = t.sex == "mujer" ? "woman" : "man";
  std::string p = std::string("full-body portrait of a ") + age + " " + ri.en + " " + who + ", " + (t.roleEn.empty() ? "villager" : t.roleEn) + ", ";
  if (!t.physicalEn.empty()) p += t.physicalEn + ", ";
  if (!t.clothingEn.empty()) p += t.clothingEn + ", ";
  p += "standing in a simple setting, Dragonbane tabletop RPG illustration, hand-painted ink and watercolor, warm earthy muted palette, soft watercolor "
       "vignette on white background, detailed linework, no text";
  return p;
}

}  // namespace dw
