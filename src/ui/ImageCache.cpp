#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image.h>
#include <stb_image_write.h>

#include "ui/ImageCache.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>

#include <algorithm>
#include <functional>

#include "util/Log.h"
#include "util/Paths.h"

#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE 0x812F
#endif
#ifndef GL_TEXTURE_MAX_LEVEL
#define GL_TEXTURE_MAX_LEVEL 0x813D
#endif
#ifndef GL_LINEAR_MIPMAP_LINEAR
#define GL_LINEAR_MIPMAP_LINEAR 0x2703
#endif

namespace dw {

namespace fs = std::filesystem;

namespace {
constexpr int kMaxTextureSide = 8192;

// Reducción por promedio de área (filtro de caja): buena calidad para miniaturas y sin dependencias.
void downscaleRgba(const unsigned char* src, int sw, int sh, unsigned char* dst, int dw, int dh) {
  const float fx = static_cast<float>(sw) / static_cast<float>(dw);
  const float fy = static_cast<float>(sh) / static_cast<float>(dh);
  for (int y = 0; y < dh; ++y) {
    const int y0 = static_cast<int>(static_cast<float>(y) * fy);
    const int y1 = std::min(sh, std::max(y0 + 1, static_cast<int>(static_cast<float>(y + 1) * fy)));
    for (int x = 0; x < dw; ++x) {
      const int x0 = static_cast<int>(static_cast<float>(x) * fx);
      const int x1 = std::min(sw, std::max(x0 + 1, static_cast<int>(static_cast<float>(x + 1) * fx)));
      unsigned long long r = 0, g = 0, b = 0, a = 0, n = 0;
      for (int yy = y0; yy < y1; ++yy) {
        const unsigned char* p = src + (static_cast<std::size_t>(yy) * static_cast<std::size_t>(sw) + static_cast<std::size_t>(x0)) * 4;
        for (int xx = x0; xx < x1; ++xx, p += 4) {
          // promedio ponderado por alfa para no oscurecer los bordes transparentes
          r += static_cast<unsigned long long>(p[0]) * p[3];
          g += static_cast<unsigned long long>(p[1]) * p[3];
          b += static_cast<unsigned long long>(p[2]) * p[3];
          a += p[3];
          ++n;
        }
      }
      unsigned char* o = dst + (static_cast<std::size_t>(y) * static_cast<std::size_t>(dw) + static_cast<std::size_t>(x)) * 4;
      if (a > 0) {
        o[0] = static_cast<unsigned char>(r / a);
        o[1] = static_cast<unsigned char>(g / a);
        o[2] = static_cast<unsigned char>(b / a);
      } else {
        o[0] = o[1] = o[2] = 0;
      }
      o[3] = static_cast<unsigned char>(n ? a / n : 0);
    }
  }
}

using GenerateMipmapFn = void (*)(unsigned int);
GenerateMipmapFn generateMipmap() {
  static GenerateMipmapFn fn = reinterpret_cast<GenerateMipmapFn>(SDL_GL_GetProcAddress("glGenerateMipmap"));
  return fn;
}
}  // namespace

ImageCache::ImageCache() { thread_ = std::thread([this] { worker(); }); }

ImageCache::~ImageCache() {
  {
    std::lock_guard lock(mutex_);
    stop_ = true;
  }
  cv_.notify_all();
  if (thread_.joinable()) thread_.join();
  clear();
}

void ImageCache::setRoot(const fs::path& projectRoot) {
  clear();
  root_ = projectRoot;
}

std::string ImageCache::makeKey(const std::string& relPath, int maxSide) { return relPath + "#" + std::to_string(maxSide); }

const Texture& ImageCache::get(const std::string& relPath, int maxSide) {
  static const Texture kEmpty{0, 0, 0, 0, 0, true};
  if (relPath.empty()) return kEmpty;
  const std::string key = makeKey(relPath, maxSide);
  auto it = textures_.find(key);
  if (it != textures_.end()) return it->second;
  it = textures_.emplace(key, Texture{}).first;
  {
    std::lock_guard lock(mutex_);
    requests_.push_back({key, relPath, maxSide});
  }
  cv_.notify_one();
  return it->second;
}

void ImageCache::worker() {
  std::unique_lock lock(mutex_);
  while (true) {
    cv_.wait(lock, [&] { return stop_ || !requests_.empty(); });
    if (stop_) return;
    Request req = std::move(requests_.front());
    requests_.pop_front();
    const fs::path root = root_;
    lock.unlock();

    Decoded d;
    d.key = req.key;
    const fs::path abs = root / paths::fromUtf8(req.relPath);
    const int side = req.maxSide > 0 ? req.maxSide : kMaxTextureSide;

    // miniatura en caché de disco
    fs::path thumb;
    std::error_code ec;
    if (req.maxSide > 0 && req.maxSide <= 512) {
      const auto mt = fs::last_write_time(abs, ec).time_since_epoch().count();
      const std::size_t h = std::hash<std::string>{}(req.relPath + "|" + std::to_string(mt) + "|" + std::to_string(req.maxSide));
      char name[40];
      std::snprintf(name, sizeof name, "%016zx.png", h);
      thumb = root / ".cache" / "thumbs" / name;
    }

    bool loaded = false;
    if (!thumb.empty() && fs::exists(thumb, ec)) {
      int w = 0, h = 0, n = 0;
      unsigned char* px = stbi_load(paths::toUtf8(thumb).c_str(), &w, &h, &n, 4);
      if (px) {
        d.w = w;
        d.h = h;
        d.rgba.assign(px, px + static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4);
        stbi_image_free(px);
        // el tamaño original no se guarda en la miniatura: se aproxima con el de la miniatura
        d.srcW = w;
        d.srcH = h;
        int sw = 0, sh = 0, sn = 0;
        if (stbi_info(paths::toUtf8(abs).c_str(), &sw, &sh, &sn)) {
          d.srcW = sw;
          d.srcH = sh;
        }
        loaded = true;
      }
    }
    if (!loaded) {
      int w = 0, h = 0, n = 0;
      unsigned char* px = stbi_load(paths::toUtf8(abs).c_str(), &w, &h, &n, 4);
      if (!px) {
        d.failed = true;
      } else {
        d.srcW = w;
        d.srcH = h;
        const int longSide = std::max(w, h);
        if (longSide > side) {
          const float s = static_cast<float>(side) / static_cast<float>(longSide);
          const int nw = std::max(1, static_cast<int>(static_cast<float>(w) * s));
          const int nh = std::max(1, static_cast<int>(static_cast<float>(h) * s));
          d.rgba.resize(static_cast<std::size_t>(nw) * static_cast<std::size_t>(nh) * 4);
          downscaleRgba(px, w, h, d.rgba.data(), nw, nh);
          d.w = nw;
          d.h = nh;
        } else {
          d.w = w;
          d.h = h;
          d.rgba.assign(px, px + static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4);
        }
        stbi_image_free(px);
        if (!thumb.empty()) {
          fs::create_directories(thumb.parent_path(), ec);
          stbi_write_png(paths::toUtf8(thumb).c_str(), d.w, d.h, 4, d.rgba.data(), d.w * 4);
        }
      }
    }
    lock.lock();
    done_.push_back(std::move(d));
  }
}

unsigned ImageCache::uploadRgba(unsigned existing, int w, int h, const unsigned char* rgba, bool linear) {
  unsigned id = existing;
  const bool fresh = id == 0;
  if (fresh) glGenTextures(1, &id);
  glBindTexture(GL_TEXTURE_2D, id);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  if (fresh) {
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, linear ? GL_LINEAR : GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, linear ? GL_LINEAR : GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
  } else {
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
  }
  return id;
}

void ImageCache::destroy(unsigned id) {
  if (id) glDeleteTextures(1, &id);
}

void ImageCache::update() {
  for (int budget = 4; budget > 0; --budget) {
    Decoded d;
    {
      std::lock_guard lock(mutex_);
      if (done_.empty()) return;
      d = std::move(done_.front());
      done_.pop_front();
    }
    const auto it = textures_.find(d.key);
    if (it == textures_.end()) continue;  // fue invalidada mientras cargaba
    if (d.failed) {
      it->second.failed = true;
      continue;
    }
    unsigned id = 0;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    const bool big = std::max(d.w, d.h) > 1024;
    GenerateMipmapFn gen = generateMipmap();
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, big && gen ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, d.w, d.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, d.rgba.data());
    if (big && gen) gen(GL_TEXTURE_2D);
    it->second = Texture{id, d.w, d.h, d.srcW, d.srcH, false};
  }
}

void ImageCache::invalidate(const std::string& relPath) {
  for (auto it = textures_.begin(); it != textures_.end();) {
    if (it->first.rfind(relPath + "#", 0) == 0) {
      destroy(it->second.id);
      it = textures_.erase(it);
    } else {
      ++it;
    }
  }
}

void ImageCache::clear() {
  {
    std::lock_guard lock(mutex_);
    requests_.clear();
    done_.clear();
  }
  for (auto& [k, t] : textures_) destroy(t.id);
  textures_.clear();
}

}  // namespace dw
