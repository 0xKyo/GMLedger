#include <SDL3/SDL_main.h>

#include <cstring>

#include "app/App.h"

namespace dw {
int runDungeonBatch(int argc, char** argv);
}

int main(int argc, char** argv) {
  if (argc >= 2 && std::strcmp(argv[1], "--gen-dungeons") == 0) return dw::runDungeonBatch(argc, argv);
  dw::App app;
  if (!app.init(argc, argv)) return 1;
  app.run();
  app.shutdown();
  return 0;
}
