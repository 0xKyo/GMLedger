#pragma once
#include <deque>
#include <memory>
#include <string>
#include <vector>

#include "ui/Workspace.h"

struct SDL_Window;
typedef struct SDL_GLContextState* SDL_GLContext;

namespace dw {

class App {
 public:
  bool init(int argc, char** argv);
  void run();
  void shutdown();

 private:
  void loadFonts();
  void saveScreenshot(const std::string& path);
  void updateTitle();
  void setWindowIcon();
  // ---- script de entrada (pruebas): inyecta ratón/teclado/texto como eventos de SDL
  struct ScriptAction {
    enum class Kind { Move, Down, Up, KeyDown, KeyUp, Text, Preedit, Wait, Shot, Ui, Quit } kind = Kind::Wait;
    float x = 0, y = 0;
    unsigned key = 0;   // SDL_Keycode
    unsigned mods = 0;  // SDL_Keymod
    int n = 0;
    std::string text;
  };
  void loadScript(const std::string& path);
  void scriptTick();
  std::deque<ScriptAction> script_;
  int scriptWait_ = 0;
  std::string pendingShot_;

  SDL_Window* window_ = nullptr;
  SDL_GLContext glContext_ = nullptr;
  bool running_ = false;
  std::string iniPath_;  // debe sobrevivir mientras ImGui lo use
  std::string lastTitle_;
  Cli cli_;
  std::unique_ptr<Workspace> workspace_;
};

}  // namespace dw
