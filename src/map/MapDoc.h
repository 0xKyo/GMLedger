#pragma once
#include <array>
#include <string>
#include <vector>

#include "core/Json.h"
#include "map/HexMap.h"

// Datos de un mapa (texto plano: <mapa>.map.json). Coordenadas en píxeles de la imagen original.
namespace dw {

struct MapPin {
  std::string id;
  float x = 0, y = 0;
  std::string icon = "pin";  // pin | city | castle | dungeon | poi | danger | quest
  std::string label;
  std::string target;        // id de entidad enlazada (vacío = ninguna)
  std::string color = "#e0b84a";
  bool hidden = false;       // oculto para los jugadores
  bool operator==(const MapPin&) const = default;
};

struct MapToken {
  std::string id;
  float x = 0, y = 0;
  std::string label;
  std::string color = "#4aa3e0";
  float size = 1.0f;         // en casillas (o en múltiplos de 'tokenBase' si no hay grilla)
  std::string entity;        // entidad enlazada (PJ/monstruo): da HP y nombre
  bool hidden = false;
  bool operator==(const MapToken&) const = default;
};

struct MapStroke {
  std::string color = "#ff5050";
  float width = 3.0f;
  std::vector<std::array<float, 2>> points;
  bool hidden = false;
  bool operator==(const MapStroke&) const = default;
};

struct MapGrid {
  std::string type = "none";  // none | square | hex
  float size = 70.0f;         // píxeles por casilla
  float offsetX = 0, offsetY = 0;
  std::string color = "#ffffff";
  float opacity = 0.25f;
  bool operator==(const MapGrid&) const = default;
};

struct MapScale {
  std::string unit = "m";
  float unitsPerPixel = 0.0f;  // 0 = sin calibrar
  float unitsPerCell = 1.5f;   // con grilla
  bool operator==(const MapScale&) const = default;
};

// Operación de niebla. Se guardan las operaciones (texto) y se rasterizan en memoria.
struct FogOp {
  enum class Shape { Circle, Rect, All } shape = Shape::Circle;
  bool reveal = true;
  float x = 0, y = 0;  // centro (círculo) o esquina (rect)
  float r = 0;         // radio (círculo)
  float w = 0, h = 0;  // tamaño (rect)
  bool operator==(const FogOp&) const = default;
};

struct MapFog {
  bool enabled = false;
  bool initialHidden = true;  // al activar la niebla, todo empieza oculto
  std::vector<FogOp> ops;
  bool operator==(const MapFog&) const = default;
};

struct MapDoc {
  std::string image;  // ruta relativa al proyecto (assets/...)
  int imageW = 0, imageH = 0;
  MapGrid grid;
  MapScale scale;
  std::vector<MapPin> pins;
  std::vector<MapToken> tokens;
  std::vector<MapStroke> strokes;
  MapFog fog;
  Json dungeon;  // descripción del generador de mazmorras (null si el mapa no salió de él); permite regenerar
  MapHex hex;  // capa de terreno hexagonal (mapas esquemáticos de diseño); sin imagen de fondo
  bool operator==(const MapDoc&) const = default;

  // Con capa hexagonal y sin imagen, el tamaño «de imagen» es el de la grilla.
  void syncHexExtent() {
    if (hex.enabled && image.empty()) {
      imageW = static_cast<int>(hex.pixelWidth() + 0.999f);
      imageH = static_cast<int>(hex.pixelHeight() + 0.999f);
    }
  }

  Json toJson() const;
  static MapDoc fromJson(const Json& j);
};

// Máscara de niebla de baja resolución: 0 = oculto, 255 = revelado.
class FogMask {
 public:
  void rebuild(const MapFog& fog, int imageW, int imageH);  // desde cero
  void apply(const FogOp& op);                              // incremental
  int width() const { return w_; }
  int height() const { return h_; }
  const std::vector<unsigned char>& data() const { return data_; }
  bool revealedAt(float imgX, float imgY) const;
  // RGBA para subir a una textura: negro con alpha = oculto*opacity.
  void toRgba(std::vector<unsigned char>& out, float hiddenAlpha) const;

 private:
  int w_ = 0, h_ = 0;
  float scale_ = 1.0f;  // píxeles de máscara por píxel de imagen
  std::vector<unsigned char> data_;
};

}  // namespace dw
