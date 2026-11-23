#include "ui/HexTiles.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <cctype>
#include <cstdio>
#include <thread>

#include "core/Json.h"

#include "stb_image.h"
#include "ui/ImageCache.h"
#include "util/Log.h"
#include "util/Paths.h"

namespace dw {

namespace fs = std::filesystem;

namespace {

bool readFile(const fs::path& path, std::vector<unsigned char>& out) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return false;
  out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  return !out.empty();
}

bool decode(const fs::path& path, int& w, int& h, std::vector<unsigned char>& rgba) {
  std::vector<unsigned char> bytes;
  if (!readFile(path, bytes)) return false;
  int n = 0;
  unsigned char* px = stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), &w, &h, &n, 4);
  if (!px) return false;
  rgba.assign(px, px + static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4);
  stbi_image_free(px);
  return true;
}

// Disposición del atlas: los elementos van en bloques de nb tiles de ancho (uno por bioma), repartidos en `fc` columnas de bloques para
// no pasar de ~8192 px de ancho ni de alto aunque haya cientos de elementos.
struct AtlasLayout {
  int fc, aw, ah;       // columnas de bloques, ancho y alto de la parte de tiles completos
  int perRow, totalH;   // mosaicos por fila y alto total, con las filas extra de capas sueltas (1 de terrenos + las de dibujos)
};
AtlasLayout atlasLayout(int nb, int nf, int tw, int th) {
  const int fc = std::max(1, std::min(nf, 8192 / std::max(1, tw * nb)));
  const int aw = tw * nb * fc, ah = th * ((nf + fc - 1) / fc);
  const int perRow = std::max(1, aw / std::max(1, tw));
  return {fc, aw, ah, perRow, ah + th * (1 + (nf + perRow - 1) / perRow)};
}

// Capas ya decodificadas, para no leer el mismo fondo una vez por cada elemento.
struct LayerCache {
  struct Img {
    int w = 0, h = 0;
    std::vector<unsigned char> px;
    bool ok = false;
  };
  std::map<std::string, Img> imgs;
  const Img& get(const HexTileFolder& folder, const std::string& pattern) {
    auto it = imgs.find(pattern);
    if (it != imgs.end()) return it->second;
    Img img;
    const std::string file = folder.find(pattern);
    img.ok = !file.empty() && decode(folder.dir / paths::fromUtf8(file), img.w, img.h, img.px);
    return imgs.emplace(pattern, std::move(img)).first->second;
  }
};

// Lleva una capa a w×h: si ya mide eso, igual; si no, la escala para que quepa (sin deformar), centrada, con muestreo bilineal premultiplicado.
LayerCache::Img fitted(const LayerCache::Img& src, int w, int h) {
  if (src.w == w && src.h == h) return src;
  LayerCache::Img out;
  out.ok = true;
  out.w = w;
  out.h = h;
  out.px.assign(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4, 0);
  const double s = std::min(static_cast<double>(w) / src.w, static_cast<double>(h) / src.h);
  const int nw = std::max(1, static_cast<int>(std::lround(src.w * s))), nh = std::max(1, static_cast<int>(std::lround(src.h * s)));
  const int ox = (w - nw) / 2, oy = (h - nh) / 2;
  auto at = [&](int x, int y, double acc[4]) {
    x = std::clamp(x, 0, src.w - 1);
    y = std::clamp(y, 0, src.h - 1);
    const unsigned char* p = &src.px[static_cast<std::size_t>(y * src.w + x) * 4];
    const double a = p[3] / 255.0;
    acc[0] += p[0] * a, acc[1] += p[1] * a, acc[2] += p[2] * a, acc[3] += a;
  };
  for (int y = 0; y < nh; ++y)
    for (int x = 0; x < nw; ++x) {
      const double fx = (x + 0.5) / s - 0.5, fy = (y + 0.5) / s - 0.5;
      const int x0 = static_cast<int>(std::floor(fx)), y0 = static_cast<int>(std::floor(fy));
      const double tx = fx - x0, ty = fy - y0;
      double acc[4] = {0, 0, 0, 0}, t[4];
      for (int k = 0; k < 4; ++k) {
        t[0] = t[1] = t[2] = t[3] = 0;
        at(x0 + (k & 1), y0 + (k >> 1), t);
        const double wgt = ((k & 1) ? tx : 1 - tx) * ((k >> 1) ? ty : 1 - ty);
        for (int c = 0; c < 4; ++c) acc[c] += t[c] * wgt;
      }
      unsigned char* d = &out.px[static_cast<std::size_t>((oy + y) * w + ox + x) * 4];
      const bool opaque = acc[3] >= 0.5;  // alfa binario, como el resto de los tiles
      if (!opaque) continue;
      for (int c = 0; c < 3; ++c) d[c] = static_cast<unsigned char>(std::clamp(acc[c] / acc[3] + 0.5, 0.0, 255.0));
      d[3] = 255;
    }
  return out;
}

// Compone las capas del tile (de abajo hacia arriba, «over» con alfa recto). false si falta alguna.
bool composeTile(const HexTileFolder& folder, const std::vector<std::string>& patterns, LayerCache& cache, int& w, int& h, std::vector<unsigned char>& out) {
  if (patterns.empty()) return false;
  for (std::size_t i = 0; i < patterns.size(); ++i) {
    const LayerCache::Img& raw = cache.get(folder, patterns[i]);
    if (!raw.ok) return false;
    if (i == 0) {
      w = raw.w;
      h = raw.h;
      out = raw.px;
      continue;
    }
    LayerCache::Img tmp;
    const LayerCache::Img& img = (raw.w == w && raw.h == h) ? raw : (tmp = fitted(raw, w, h));  // una capa de otro tamaño se escala para que quepa
    for (std::size_t p = 0; p < out.size(); p += 4) {
      const unsigned char* s = &img.px[p];
      if (s[3] == 0) continue;
      unsigned char* d = &out[p];
      if (s[3] == 255 || d[3] == 0) {
        d[0] = s[0], d[1] = s[1], d[2] = s[2], d[3] = s[3];
        continue;
      }
      const float sa = s[3] / 255.0f, da = d[3] / 255.0f, oa = sa + da * (1 - sa);
      for (int k = 0; k < 3; ++k) d[k] = static_cast<unsigned char>(std::min(255.0f, (s[k] * sa + d[k] * da * (1 - sa)) / oa + 0.5f));
      d[3] = static_cast<unsigned char>(std::min(255.0f, oa * 255.0f + 0.5f));
    }
  }
  return true;
}

}  // namespace

HexTileFolder HexTileFolder::scan(const fs::path& dir) {
  HexTileFolder f;
  f.dir = dir;
  std::error_code ec;
  for (const auto& e : fs::recursive_directory_iterator(dir, ec)) {  // «terrain/…», «features/…» y los archivos sueltos
    if (e.path().extension() == ".png") f.names.push_back(paths::toUtf8(e.path().lexically_relative(dir).generic_u8string()));
  }
  std::sort(f.names.begin(), f.names.end());
  return f;
}

std::string HexTileFolder::find(const std::string& pattern) const {
  if (pattern.empty()) return {};
  if (pattern.back() != '*') {
    return std::find(names.begin(), names.end(), pattern) != names.end() ? pattern : std::string{};
  }
  const std::string prefix = pattern.substr(0, pattern.size() - 1);
  for (const auto& n : names)
    if (n.compare(0, prefix.size(), prefix) == 0) return n;
  return {};
}

HexTileAtlas::~HexTileAtlas() { release(); }

void HexTileAtlas::release() {
  if (tex_) ImageCache::destroy(tex_);
  tex_ = 0;
}

void HexTileAtlas::build(const std::shared_ptr<Job>& job) {
  const HexStyle& st = job->style;
  const int nb = static_cast<int>(st.biomes.size()), nf = static_cast<int>(st.features.size());
  const int tw = job->tw, th = job->th;
  const AtlasLayout lay = atlasLayout(nb, nf, tw, th);
  const int aw = lay.aw, ah = lay.totalH;
  job->present.assign(st.tileCount(), 0);
  job->avg.assign(st.tileCount(), 0);
  job->terrPresent.assign(static_cast<std::size_t>(nb), 0);
  job->featPresent.assign(static_cast<std::size_t>(nf), 0);
  std::error_code ec;
  if (!fs::is_directory(job->dir, ec)) {
    job->done = true;
    return;
  }
  const HexTileFolder folder = HexTileFolder::scan(job->dir);
  job->atlas.assign(static_cast<std::size_t>(aw) * static_cast<std::size_t>(ah) * 4, 0);
  LayerCache cache;
  // Reduce `src` (w×h) a tw×th por promedio de área (alfa premultiplicado) y lo copia con su esquina en (ox, oy) del atlas.
  // Devuelve el color medio de lo opaco (0 si no hay nada).
  auto put = [&](const std::vector<unsigned char>& src, int w, int h, int ox, int oy) -> ImU32 {
    double sum[4] = {0, 0, 0, 0};
    for (int y = 0; y < th; ++y) {
      const int y0 = y * h / th, y1 = std::max(y0 + 1, (y + 1) * h / th);
      for (int x = 0; x < tw; ++x) {
        const int x0 = x * w / tw, x1 = std::max(x0 + 1, (x + 1) * w / tw);
        double acc[4] = {0, 0, 0, 0};
        for (int sy = y0; sy < y1; ++sy)
          for (int sx = x0; sx < x1; ++sx) {
            const unsigned char* sp = &src[static_cast<std::size_t>(sy * w + sx) * 4];
            const double a = sp[3] / 255.0;
            acc[0] += sp[0] * a;
            acc[1] += sp[1] * a;
            acc[2] += sp[2] * a;
            acc[3] += a;
          }
        const double n = static_cast<double>((y1 - y0) * (x1 - x0));
        unsigned char* d = &job->atlas[(static_cast<std::size_t>(oy + y) * static_cast<std::size_t>(aw) + static_cast<std::size_t>(ox + x)) * 4];
        const double a = acc[3] / n;
        for (int k = 0; k < 3; ++k) d[k] = static_cast<unsigned char>(a > 1e-6 ? std::min(255.0, acc[k] / acc[3]) : 0.0);
        d[3] = static_cast<unsigned char>(std::min(255.0, a * 255.0));
        if (a > 0.5) {
          sum[0] += d[0];
          sum[1] += d[1];
          sum[2] += d[2];
          sum[3] += 1;
        }
      }
    }
    if (sum[3] <= 0) return 0;
    return IM_COL32(static_cast<int>(sum[0] / sum[3]), static_cast<int>(sum[1] / sum[3]), static_cast<int>(sum[2] / sum[3]), 255);
  };
  for (int b = 0; b < nb; ++b)
    for (int f = 0; f < nf; ++f) {
      const HexCell cell{st.biomes[static_cast<std::size_t>(b)].code, st.features[static_cast<std::size_t>(f)].code, '0'};
      const std::vector<std::string> patterns = st.layerPatterns(cell);
      if (patterns.empty()) continue;  // combinación sin tile por diseño (el mar de martins)
      int w = 0, h = 0;
      std::vector<unsigned char> src;
      if (!composeTile(folder, patterns, cache, w, h, src)) {
        ++job->missing;
        continue;
      }
      ++job->found;
      const std::size_t idx = static_cast<std::size_t>(b * nf + f);
      job->present[idx] = 1;
      job->avg[idx] = put(src, w, h, ((f % lay.fc) * nb + b) * tw, (f / lay.fc) * th);
    }
  // capas sueltas (solo estilos de dos capas, como classic): los terrenos en la primera fila extra y los dibujos debajo, para poder
  // dibujar caminos y ríos entre el terreno y los dibujos
  if (!st.pointy && nb > 0 && nf > 0) {
    auto single = [&](const std::string& pattern, int ox, int oy) {
      const LayerCache::Img& raw = cache.get(folder, pattern);
      if (!raw.ok) return false;
      LayerCache::Img tmp;
      const LayerCache::Img& img = (raw.w == st.tileW && raw.h == st.tileH) ? raw : (tmp = fitted(raw, st.tileW, st.tileH));
      put(img.px, img.w, img.h, ox, oy);
      return true;
    };
    for (int b = 0; b < nb; ++b) {
      const auto pats = st.layerPatterns(HexCell{st.biomes[static_cast<std::size_t>(b)].code, st.features[0].code, '0'});
      if (pats.size() == 2 && single(pats[0], b * tw, lay.ah)) job->terrPresent[static_cast<std::size_t>(b)] = 1;
    }
    for (int f = 0; f < nf; ++f) {
      const auto pats = st.layerPatterns(HexCell{st.biomes[0].code, st.features[static_cast<std::size_t>(f)].code, '0'});
      if (pats.size() == 2 && single(pats[1], (f % lay.perRow) * tw, lay.ah + th * (1 + f / lay.perRow))) job->featPresent[static_cast<std::size_t>(f)] = 1;
    }
  }
  job->done = true;
}

namespace {

// Firma barata de la carpeta de tiles: nombre, tamaño y fecha de cada PNG de «terrain/» y «features/».
std::string folderSignature(const fs::path& dir) {
  std::string sig;
  std::error_code ec;
  for (const char* sub : {"terrain", "features"})
    for (const auto& e : fs::directory_iterator(dir / sub, ec)) {
      if (e.path().extension() != ".png") continue;
      std::error_code e2;
      sig += paths::toUtf8(e.path().filename().u8string());
      sig += '|' + std::to_string(e.file_size(e2)) + '|' + std::to_string(e.last_write_time(e2).time_since_epoch().count()) + ';';
    }
  return sig;
}

std::string hashFile(const fs::path& path) {
  std::vector<unsigned char> bytes;
  if (!readFile(path, bytes)) return {};
  std::uint64_t h = 1469598103934665603ull;  // FNV-1a
  for (unsigned char b : bytes) h = (h ^ b) * 1099511628211ull;
  char buf[24];
  std::snprintf(buf, sizeof buf, "%016llx", static_cast<unsigned long long>(h));
  return buf;
}

std::string prettyLabel(std::string stem) {
  for (char& c : stem)
    if (c == '_') c = ' ';
  return stem;
}

}  // namespace

bool reconcileHexFeatures(const fs::path& dir, HexStyle& st) {
  if (st.pointy) return false;  // martins nombra sus archivos por familia y número, no por elemento
  const fs::path fdir = dir / "features";
  std::error_code ec;
  if (!fs::is_directory(fdir, ec)) return false;
  // PNG presentes: nombre sin extensión → hash
  std::map<std::string, std::string> files;
  for (const auto& e : fs::directory_iterator(fdir, ec))
    if (e.path().extension() == ".png") files[paths::toUtf8(e.path().stem().u8string())] = hashFile(e.path());
  // manifiesto: código → {archivo, hash}
  struct Entry {
    std::string file, hash;
  };
  std::map<int, Entry> manifest;
  const fs::path mpath = dir / "features.json";
  bool hadManifest = false;
  {
    std::vector<unsigned char> bytes;
    if (readFile(mpath, bytes)) {
      try {
        const Json j = Json::parse(std::string(bytes.begin(), bytes.end()));
        if (j.contains("features") && j["features"].is_array()) {
          hadManifest = true;
          for (const auto& f : j["features"])
            if (f.is_object() && f.contains("code") && f["code"].is_number_integer())
              manifest[f.value("code", 0)] = {f.value("file", std::string()), f.value("hash", std::string())};
        }
      } catch (const std::exception& ex) {
        logger::warn("features.json inválido: {}", ex.what());
      }
    }
  }
  bool changed = false;
  auto byCode = [&](int code) -> HexFeature* {
    for (auto& f : st.features)
      if (static_cast<unsigned char>(f.code) == code) return &f;
    return nullptr;
  };
  // 1. el manifiesto manda sobre la tabla (renombres anteriores) y añade los elementos que la tabla no conoce
  for (const auto& [code, en] : manifest) {
    if (en.file.empty()) continue;
    if (HexFeature* f = byCode(code)) {
      if (f->file != en.file) {
        f->file = en.file;
        changed = true;
      }
    } else {
      st.features.push_back({static_cast<char>(code), static_cast<int>(st.features.size()) + 1, en.file, hexInternLabel(prettyLabel(en.file)), 0, false});
      changed = true;
    }
  }
  // 2. renombrados: un elemento sin archivo cuyo contenido (hash) aparece con otro nombre conserva su código
  std::set<std::string> used;
  for (const auto& f : st.features)
    if (files.count(f.file)) used.insert(f.file);
  for (auto& f : st.features) {
    if (files.count(f.file)) continue;
    const auto it = manifest.find(static_cast<unsigned char>(f.code));
    if (it == manifest.end() || it->second.hash.empty()) continue;
    for (const auto& [name, hash] : files)
      if (!used.count(name) && hash == it->second.hash) {
        logger::info("Tiles: «{}» ahora se llama «{}»", f.file, name);
        f.file = name;
        used.insert(name);
        changed = true;
        break;
      }
  }
  // 2b. sin hash anotado (primera lectura): «desert_16_watchTower» y «watchtower» son el mismo elemento (se ignora el prefijo «familia_NN_» y las mayúsculas)
  auto core = [](std::string n) {
    std::size_t i = 0, us = 0;
    int seen = 0;
    for (; i < n.size() && seen < 2; ++i)
      if (n[i] == '_') {
        ++seen;
        us = i + 1;
      }
    if (seen == 2) n = n.substr(us);
    for (char& c : n) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return n;
  };
  for (auto& f : st.features) {
    if (files.count(f.file)) continue;
    for (const auto& [name, hash] : files)
      if (!used.count(name) && !core(f.file).empty() && core(f.file) == core(name)) {
        logger::info("Tiles: «{}» ahora se llama «{}»", f.file, name);
        f.file = name;
        used.insert(name);
        changed = true;
        break;
      }
  }
  // 3. archivos nuevos: reciben un código libre
  std::set<int> taken;
  for (const auto& f : st.features) taken.insert(static_cast<unsigned char>(f.code));
  int next = 0x21;
  auto freeCode = [&]() {
    for (; next <= 0xFF; ++next) {
      if (next == 0x7F || (next >= 0x80 && next < 0xA1) || taken.count(next)) continue;
      taken.insert(next);
      return next++;
    }
    return -1;
  };
  for (const auto& [name, hash] : files) {
    if (used.count(name)) continue;
    const int code = freeCode();
    if (code < 0) {
      logger::warn("Tiles: no quedan códigos libres para «{}»", name);
      continue;
    }
    st.features.push_back({static_cast<char>(code), static_cast<int>(st.features.size()) + 1, name, hexInternLabel(prettyLabel(name)), 0, false});
    used.insert(name);
    changed = true;
    logger::info("Tiles: elemento nuevo «{}» con el código {}", name, code);
  }
  // 4. se anota el estado actual (código, archivo y contenido) para reconocer los renombres futuros
  Json out = Json::object();
  Json arr = Json::array();
  bool differs = !hadManifest;
  for (const auto& f : st.features) {
    const auto fi = files.find(f.file);
    Json o = Json::object({{"code", static_cast<int>(static_cast<unsigned char>(f.code))}, {"file", f.file}});
    if (fi != files.end()) o["hash"] = fi->second;
    arr.push_back(std::move(o));
    const auto mi = manifest.find(static_cast<unsigned char>(f.code));
    if (mi == manifest.end() || mi->second.file != f.file || (fi != files.end() && mi->second.hash != fi->second)) differs = true;
  }
  if (manifest.size() != st.features.size()) differs = true;
  if (differs) {
    out["features"] = std::move(arr);
    std::ofstream o(mpath, std::ios::binary);
    if (o) o << out.dump(1);
  }
  return changed;
}

bool HexTileAtlas::ensure(const fs::path& dir, const HexStyle& style) {
  // la carpeta de tiles se vigila cada par de segundos: archivos nuevos o renombrados se recogen sin reiniciar
  const auto now = std::chrono::steady_clock::now();
  if (tried_ && dir == dir_ && now - lastCheck_ > std::chrono::seconds(2)) {
    lastCheck_ = now;
    if (folderSignature(dir) != sig_) tried_ = false;
  }
  if (!tried_ || dir != dir_ || &style != style_) {
    release();
    dir_ = dir;
    style_ = &style;
    tried_ = true;
    lastCheck_ = now;
    sig_ = folderSignature(dir);
    if (!style.pointy) reconcileHexFeatures(dir, hexStyleMutable(style.id));
    missing_ = 0;
    tw_ = std::max(8, style.tileW / 2);
    th_ = std::max(8, (style.tileH + 1) / 2);
    present_.assign(style.tileCount(), 0);
    avg_.assign(present_.size(), 0);
    job_ = std::make_shared<Job>();
    job_->dir = dir;
    job_->style = style;
    job_->tw = tw_;
    job_->th = th_;
    std::thread([job = job_] { HexTileAtlas::build(job); }).detach();  // si cambia la carpeta, el hilo viejo termina solo
    return false;
  }
  if (job_ && job_->done) {
    std::shared_ptr<Job> job = std::move(job_);
    missing_ = job->missing;
    if (job->found == 0) {
      logger::warn("Tiles hexagonales: no se encontró ninguno en {}", dir_.string());
    } else {
      present_ = std::move(job->present);
      avg_ = std::move(job->avg);
      terrPresent_ = std::move(job->terrPresent);
      featPresent_ = std::move(job->featPresent);
      const AtlasLayout lay = atlasLayout(static_cast<int>(job->style.biomes.size()), static_cast<int>(job->style.features.size()), tw_, th_);
      tex_ = ImageCache::uploadRgba(0, lay.aw, lay.totalH, job->atlas.data(), true);
      logger::info("Tiles hexagonales ({}): {} cargados desde {} ({} faltan)", style.id, job->found, dir_.string(), job->missing);
    }
  }
  return ready();
}

bool HexTileAtlas::uv(const HexCell& cell, ImVec2& a, ImVec2& b) const {
  if (!tex_ || !style_) return false;
  const int bi = style_->biomeIndex(cell.biome), fi = style_->featureIndex(cell.feature);
  if (bi < 0 || fi < 0 || !present_[static_cast<std::size_t>(bi) * style_->features.size() + static_cast<std::size_t>(fi)]) return false;
  const int nbi = static_cast<int>(style_->biomes.size()), nfi = static_cast<int>(style_->features.size());
  const AtlasLayout lay = atlasLayout(nbi, nfi, tw_, th_);
  const float x0 = static_cast<float>((fi % lay.fc) * nbi + bi) * static_cast<float>(tw_) / static_cast<float>(lay.aw);
  const float y0 = static_cast<float>(fi / lay.fc) * static_cast<float>(th_) / static_cast<float>(lay.totalH);
  a = ImVec2(x0, y0);
  b = ImVec2(x0 + static_cast<float>(tw_) / static_cast<float>(lay.aw), y0 + static_cast<float>(th_) / static_cast<float>(lay.totalH));
  return true;
}

bool HexTileAtlas::uvTerrain(char biome, ImVec2& a, ImVec2& b) const {
  if (!tex_ || !style_) return false;
  const int bi = style_->biomeIndex(biome);
  if (bi < 0 || static_cast<std::size_t>(bi) >= terrPresent_.size() || !terrPresent_[static_cast<std::size_t>(bi)]) return false;
  const int nbi = static_cast<int>(style_->biomes.size()), nfi = static_cast<int>(style_->features.size());
  const AtlasLayout lay = atlasLayout(nbi, nfi, tw_, th_);
  const float x0 = static_cast<float>(bi * tw_) / static_cast<float>(lay.aw), y0 = static_cast<float>(lay.ah) / static_cast<float>(lay.totalH);
  a = ImVec2(x0, y0);
  b = ImVec2(x0 + static_cast<float>(tw_) / static_cast<float>(lay.aw), y0 + static_cast<float>(th_) / static_cast<float>(lay.totalH));
  return true;
}

bool HexTileAtlas::uvFeature(char feature, ImVec2& a, ImVec2& b) const {
  if (!tex_ || !style_) return false;
  const int fi = style_->featureIndex(feature);
  if (fi < 0 || static_cast<std::size_t>(fi) >= featPresent_.size() || !featPresent_[static_cast<std::size_t>(fi)]) return false;
  const int nbi = static_cast<int>(style_->biomes.size()), nfi = static_cast<int>(style_->features.size());
  const AtlasLayout lay = atlasLayout(nbi, nfi, tw_, th_);
  const float x0 = static_cast<float>((fi % lay.perRow) * tw_) / static_cast<float>(lay.aw);
  const float y0 = static_cast<float>(lay.ah + th_ * (1 + fi / lay.perRow)) / static_cast<float>(lay.totalH);
  a = ImVec2(x0, y0);
  b = ImVec2(x0 + static_cast<float>(tw_) / static_cast<float>(lay.aw), y0 + static_cast<float>(th_) / static_cast<float>(lay.totalH));
  return true;
}

ImU32 HexTileAtlas::average(const HexCell& cell) const {
  if (!style_) return 0;
  const std::size_t i = style_->tileIndex(cell);
  return i < avg_.size() ? avg_[i] : 0;
}

bool loadHexTileFull(const HexTileFolder& folder, const HexStyle& style, const HexCell& cell, int& w, int& h, std::vector<unsigned char>& rgba) {
  LayerCache cache;
  return composeTile(folder, style.layerPatterns(cell), cache, w, h, rgba);
}

}  // namespace dw
