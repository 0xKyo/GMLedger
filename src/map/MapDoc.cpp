#include "map/MapDoc.h"

#include <algorithm>
#include <cmath>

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

Json round2(float v) { return std::round(v * 100.0f) / 100.0f; }

}  // namespace

Json MapDoc::toJson() const {
  Json j = Json::object();
  j["format"] = 1;
  j["image"] = image;
  if (imageW > 0) j["image_size"] = Json::array({imageW, imageH});
  j["grid"] = Json::object({{"type", grid.type},
                            {"size", round2(grid.size)},
                            {"offset", Json::array({round2(grid.offsetX), round2(grid.offsetY)})},
                            {"color", grid.color},
                            {"opacity", round2(grid.opacity)}});
  j["scale"] = Json::object({{"unit", scale.unit},
                             {"units_per_pixel", scale.unitsPerPixel},
                             {"units_per_cell", round2(scale.unitsPerCell)}});

  Json jp = Json::array();
  for (const auto& p : pins) {
    Json o = Json::object({{"id", p.id}, {"x", round2(p.x)}, {"y", round2(p.y)}, {"icon", p.icon}, {"label", p.label}});
    if (!p.target.empty()) o["target"] = p.target;
    if (p.color != "#e0b84a") o["color"] = p.color;
    if (p.hidden) o["hidden"] = true;
    jp.push_back(std::move(o));
  }
  j["pins"] = std::move(jp);

  Json jt = Json::array();
  for (const auto& t : tokens) {
    Json o = Json::object(
        {{"id", t.id}, {"x", round2(t.x)}, {"y", round2(t.y)}, {"label", t.label}, {"color", t.color}, {"size", t.size}});
    if (!t.entity.empty()) o["entity"] = t.entity;
    if (t.hidden) o["hidden"] = true;
    jt.push_back(std::move(o));
  }
  j["tokens"] = std::move(jt);

  Json js = Json::array();
  for (const auto& s : strokes) {
    Json pts = Json::array();
    for (const auto& pt : s.points) pts.push_back(Json::array({round2(pt[0]), round2(pt[1])}));
    Json o = Json::object({{"color", s.color}, {"width", s.width}, {"points", std::move(pts)}});
    if (s.hidden) o["hidden"] = true;
    js.push_back(std::move(o));
  }
  j["strokes"] = std::move(js);

  Json jf = Json::object({{"enabled", fog.enabled}, {"initial", fog.initialHidden ? "hidden" : "revealed"}});
  Json ops = Json::array();
  for (const auto& op : fog.ops) {
    Json o = Json::object({{"op", op.reveal ? "reveal" : "hide"}});
    switch (op.shape) {
      case FogOp::Shape::Circle:
        o["shape"] = "circle";
        o["x"] = round2(op.x);
        o["y"] = round2(op.y);
        o["r"] = round2(op.r);
        break;
      case FogOp::Shape::Rect:
        o["shape"] = "rect";
        o["x"] = round2(op.x);
        o["y"] = round2(op.y);
        o["w"] = round2(op.w);
        o["h"] = round2(op.h);
        break;
      case FogOp::Shape::All: o["shape"] = "all"; break;
    }
    ops.push_back(std::move(o));
  }
  jf["ops"] = std::move(ops);
  j["fog"] = std::move(jf);
  if (hex.enabled) j["hex"] = hex.toJson();
  if (dungeon.is_object()) j["dungeon"] = dungeon;
  return j;
}

MapDoc MapDoc::fromJson(const Json& j) {
  MapDoc d;
  if (!j.is_object()) return d;
  d.image = get<std::string>(j, "image", "");
  if (j.contains("image_size") && j["image_size"].is_array() && j["image_size"].size() == 2) {
    d.imageW = j["image_size"][0].get<int>();
    d.imageH = j["image_size"][1].get<int>();
  }
  if (j.contains("grid") && j["grid"].is_object()) {
    const Json& g = j["grid"];
    d.grid.type = get<std::string>(g, "type", "none");
    d.grid.size = get<float>(g, "size", 70.0f);
    if (g.contains("offset") && g["offset"].is_array() && g["offset"].size() == 2) {
      d.grid.offsetX = g["offset"][0].get<float>();
      d.grid.offsetY = g["offset"][1].get<float>();
    }
    d.grid.color = get<std::string>(g, "color", "#ffffff");
    d.grid.opacity = get<float>(g, "opacity", 0.25f);
  }
  if (j.contains("scale") && j["scale"].is_object()) {
    const Json& s = j["scale"];
    d.scale.unit = get<std::string>(s, "unit", "m");
    d.scale.unitsPerPixel = get<float>(s, "units_per_pixel", 0.0f);
    d.scale.unitsPerCell = get<float>(s, "units_per_cell", 1.5f);
  }
  if (j.contains("pins") && j["pins"].is_array())
    for (const auto& o : j["pins"]) {
      MapPin p;
      p.id = get<std::string>(o, "id", "");
      p.x = get<float>(o, "x", 0);
      p.y = get<float>(o, "y", 0);
      p.icon = get<std::string>(o, "icon", "pin");
      p.label = get<std::string>(o, "label", "");
      p.target = get<std::string>(o, "target", "");
      p.color = get<std::string>(o, "color", "#e0b84a");
      p.hidden = get<bool>(o, "hidden", false);
      d.pins.push_back(std::move(p));
    }
  if (j.contains("tokens") && j["tokens"].is_array())
    for (const auto& o : j["tokens"]) {
      MapToken t;
      t.id = get<std::string>(o, "id", "");
      t.x = get<float>(o, "x", 0);
      t.y = get<float>(o, "y", 0);
      t.label = get<std::string>(o, "label", "");
      t.color = get<std::string>(o, "color", "#4aa3e0");
      t.size = get<float>(o, "size", 1.0f);
      t.entity = get<std::string>(o, "entity", "");
      t.hidden = get<bool>(o, "hidden", false);
      d.tokens.push_back(std::move(t));
    }
  if (j.contains("strokes") && j["strokes"].is_array())
    for (const auto& o : j["strokes"]) {
      MapStroke s;
      s.color = get<std::string>(o, "color", "#ff5050");
      s.width = get<float>(o, "width", 3.0f);
      s.hidden = get<bool>(o, "hidden", false);
      if (o.contains("points") && o["points"].is_array())
        for (const auto& pt : o["points"])
          if (pt.is_array() && pt.size() == 2) s.points.push_back({pt[0].get<float>(), pt[1].get<float>()});
      d.strokes.push_back(std::move(s));
    }
  if (j.contains("fog") && j["fog"].is_object()) {
    const Json& f = j["fog"];
    d.fog.enabled = get<bool>(f, "enabled", false);
    d.fog.initialHidden = get<std::string>(f, "initial", "hidden") != "revealed";
    if (f.contains("ops") && f["ops"].is_array())
      for (const auto& o : f["ops"]) {
        FogOp op;
        op.reveal = get<std::string>(o, "op", "reveal") != "hide";
        const std::string shape = get<std::string>(o, "shape", "circle");
        op.shape = shape == "rect" ? FogOp::Shape::Rect : shape == "all" ? FogOp::Shape::All : FogOp::Shape::Circle;
        op.x = get<float>(o, "x", 0);
        op.y = get<float>(o, "y", 0);
        op.r = get<float>(o, "r", 0);
        op.w = get<float>(o, "w", 0);
        op.h = get<float>(o, "h", 0);
        d.fog.ops.push_back(op);
      }
  }
  if (j.contains("dungeon") && j["dungeon"].is_object()) d.dungeon = j["dungeon"];
  if (j.contains("hex") && j["hex"].is_object()) d.hex = MapHex::fromJson(j["hex"]);
  d.syncHexExtent();
  return d;
}

// ------------------------------------------------------------------------------------------ niebla

void FogMask::rebuild(const MapFog& fog, int imageW, int imageH) {
  const int maxSide = 1024;
  const float longSide = static_cast<float>(std::max(1, std::max(imageW, imageH)));
  scale_ = std::min(1.0f, static_cast<float>(maxSide) / longSide);
  w_ = std::max(1, static_cast<int>(std::ceil(static_cast<float>(imageW) * scale_)));
  h_ = std::max(1, static_cast<int>(std::ceil(static_cast<float>(imageH) * scale_)));
  data_.assign(static_cast<std::size_t>(w_) * static_cast<std::size_t>(h_), fog.initialHidden ? 0 : 255);
  for (const auto& op : fog.ops) apply(op);
}

void FogMask::apply(const FogOp& op) {
  if (w_ == 0 || h_ == 0) return;
  const unsigned char v = op.reveal ? 255 : 0;
  if (op.shape == FogOp::Shape::All) {
    std::fill(data_.begin(), data_.end(), v);
    return;
  }
  int x0, y0, x1, y1;
  if (op.shape == FogOp::Shape::Circle) {
    x0 = static_cast<int>(std::floor((op.x - op.r) * scale_));
    x1 = static_cast<int>(std::ceil((op.x + op.r) * scale_));
    y0 = static_cast<int>(std::floor((op.y - op.r) * scale_));
    y1 = static_cast<int>(std::ceil((op.y + op.r) * scale_));
  } else {
    x0 = static_cast<int>(std::floor(std::min(op.x, op.x + op.w) * scale_));
    x1 = static_cast<int>(std::ceil(std::max(op.x, op.x + op.w) * scale_));
    y0 = static_cast<int>(std::floor(std::min(op.y, op.y + op.h) * scale_));
    y1 = static_cast<int>(std::ceil(std::max(op.y, op.y + op.h) * scale_));
  }
  x0 = std::clamp(x0, 0, w_ - 1);
  x1 = std::clamp(x1, 0, w_ - 1);
  y0 = std::clamp(y0, 0, h_ - 1);
  y1 = std::clamp(y1, 0, h_ - 1);
  const float cx = op.x * scale_, cy = op.y * scale_, r = op.r * scale_;
  for (int y = y0; y <= y1; ++y)
    for (int x = x0; x <= x1; ++x) {
      if (op.shape == FogOp::Shape::Circle) {
        const float dx = static_cast<float>(x) + 0.5f - cx;
        const float dy = static_cast<float>(y) + 0.5f - cy;
        if (dx * dx + dy * dy > r * r) continue;
      }
      data_[static_cast<std::size_t>(y) * static_cast<std::size_t>(w_) + static_cast<std::size_t>(x)] = v;
    }
}

bool FogMask::revealedAt(float imgX, float imgY) const {
  if (w_ == 0) return true;
  const int x = std::clamp(static_cast<int>(imgX * scale_), 0, w_ - 1);
  const int y = std::clamp(static_cast<int>(imgY * scale_), 0, h_ - 1);
  return data_[static_cast<std::size_t>(y) * static_cast<std::size_t>(w_) + static_cast<std::size_t>(x)] > 127;
}

void FogMask::toRgba(std::vector<unsigned char>& out, float hiddenAlpha) const {
  out.resize(data_.size() * 4);
  const auto a = static_cast<unsigned char>(std::clamp(hiddenAlpha, 0.0f, 1.0f) * 255.0f);
  for (std::size_t i = 0; i < data_.size(); ++i) {
    out[i * 4 + 0] = 0;
    out[i * 4 + 1] = 0;
    out[i * 4 + 2] = 0;
    out[i * 4 + 3] = data_[i] > 127 ? 0 : a;
  }
}

}  // namespace dw
