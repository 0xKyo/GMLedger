#pragma once
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace dw {

struct Texture {
  unsigned id = 0;      // textura OpenGL (0 = todavía no está lista)
  int w = 0, h = 0;     // tamaño de la textura (puede estar reducida)
  int srcW = 0, srcH = 0;  // tamaño de la imagen original
  bool failed = false;
  bool ready() const { return id != 0; }
};

// Decodifica imágenes en un hilo, genera miniaturas cacheadas en disco (.cache/thumbs) y sube las texturas a la GPU.
class ImageCache {
 public:
  ImageCache();
  ~ImageCache();
  ImageCache(const ImageCache&) = delete;
  ImageCache& operator=(const ImageCache&) = delete;

  void setRoot(const std::filesystem::path& projectRoot);
  // maxSide > 0: reduce a ese lado máximo (miniaturas ≤ 512 se cachean en disco). 0 = tamaño completo (limitado a 8192).
  const Texture& get(const std::string& relPath, int maxSide = 0);
  // Llamar una vez por frame (hilo de GL): sube las texturas decodificadas.
  void update();
  void invalidate(const std::string& relPath);
  void clear();

  // Textura dinámica RGBA (niebla): crea o actualiza.
  static unsigned uploadRgba(unsigned existing, int w, int h, const unsigned char* rgba, bool linear = true);
  static void destroy(unsigned id);

 private:
  struct Request {
    std::string key, relPath;
    int maxSide;
  };
  struct Decoded {
    std::string key;
    int w = 0, h = 0, srcW = 0, srcH = 0;
    std::vector<unsigned char> rgba;
    bool failed = false;
  };

  void worker();
  static std::string makeKey(const std::string& relPath, int maxSide);

  std::filesystem::path root_;
  std::unordered_map<std::string, Texture> textures_;
  std::mutex mutex_;
  std::condition_variable cv_;
  std::deque<Request> requests_;
  std::deque<Decoded> done_;
  bool stop_ = false;
  std::thread thread_;
};

}  // namespace dw
