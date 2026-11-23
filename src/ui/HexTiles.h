#pragma once
#include <atomic>
#include <chrono>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "imgui.h"
#include "map/HexMap.h"

namespace dw {

// Listado de la carpeta de tiles, para resolver patrones como «desert_01_*» sin recorrerla una y otra vez.
struct HexTileFolder {
  std::filesystem::path dir;
  std::vector<std::string> names;
  static HexTileFolder scan(const std::filesystem::path& dir);
  // Nombre de archivo que cumple el patrón (exacto, o prefijo si termina en '*'); vacío si no hay.
  std::string find(const std::string& pattern) const;
};

// Los tiles hexagonales de una carpeta empaquetados en una sola textura (a media resolución) para dibujar el mapa con
// pocas llamadas. La primera vez se decodifican en un hilo; si cambia la carpeta o el juego de tiles, se vuelve a cargar.
class HexTileAtlas {
 public:
  ~HexTileAtlas();
  // true si hay un atlas utilizable para esa carpeta y ese juego de tiles (mientras carga devuelve false y loading() es true).
  bool ensure(const std::filesystem::path& dir, const HexStyle& style);
  bool ready() const { return tex_ != 0; }
  bool loading() const { return job_ && !job_->done; }
  unsigned texture() const { return tex_; }
  int missing() const { return missing_; }  // tiles que la carpeta no tiene (no cuenta el mar de martins, que no usa tile)
  // Rectángulo UV del tile; false si no existe.
  bool uv(const HexCell& cell, ImVec2& a, ImVec2& b) const;
  // Capas sueltas (solo estilos de dos capas): el fondo del bioma y el dibujo del elemento por separado. false si no hay.
  bool uvTerrain(char biome, ImVec2& a, ImVec2& b) const;
  bool uvFeature(char feature, ImVec2& a, ImVec2& b) const;
  // Color medio del tile (para dibujar sin detalle al alejarse); 0 si no existe.
  ImU32 average(const HexCell& cell) const;

 private:
  struct Job {
    std::filesystem::path dir;
    HexStyle style;  // copia: la lista de elementos puede cambiar en la interfaz mientras el hilo trabaja
    int tw = 0, th = 0;
    std::atomic<bool> done{false};
    std::vector<unsigned char> atlas;  // RGBA del atlas completo
    std::vector<char> present;
    std::vector<char> terrPresent, featPresent;
    std::vector<ImU32> avg;
    int found = 0, missing = 0;
  };
  static void build(const std::shared_ptr<Job>& job);
  std::shared_ptr<Job> job_;
  std::filesystem::path dir_;
  const HexStyle* style_ = nullptr;
  bool tried_ = false;
  std::string sig_;                                       // firma de la carpeta de tiles (nombres, tamaños y fechas)
  std::chrono::steady_clock::time_point lastCheck_{};     // última vez que se miró si cambió la carpeta
  unsigned tex_ = 0;
  int tw_ = 0, th_ = 0;
  int missing_ = 0;
  std::vector<char> present_;
  std::vector<char> terrPresent_, featPresent_;
  std::vector<ImU32> avg_;
  void release();
};

// Hace que la lista de elementos de classic coincida con los PNG de «features/»: los archivos nuevos reciben un código libre, los
// renombrados (mismo contenido) conservan el suyo y todo queda anotado en «features.json» de la carpeta. true si la lista cambió.
bool reconcileHexFeatures(const std::filesystem::path& dir, HexStyle& style);

// Lee un tile completo (resolución original). false si falta o no se puede decodificar.
bool loadHexTileFull(const HexTileFolder& folder, const HexStyle& style, const HexCell& cell, int& w, int& h, std::vector<unsigned char>& rgba);

}  // namespace dw
