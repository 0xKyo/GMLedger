#include "app/App.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#include <stb_image_write.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>

#include "backends/imgui_impl_opengl3.h"
#include "backends/imgui_impl_sdl3.h"
#include "imgui.h"
#include "ui/Fonts.h"
#include "ui/RichEdit.h"
#include "util/Log.h"
#include "util/Paths.h"

// Generado por CMake (cmake/EmbedFile.cmake): Roboto-Medium.ttf de ImGui (Apache 2.0)
extern const unsigned char g_fontRoboto[];
extern const unsigned long long g_fontRoboto_size;
// Cousine (monoespaciada, Apache 2.0): código y bloques de código
extern const unsigned char g_fontCousine[];
extern const unsigned long long g_fontCousine_size;
// Roboto Bold / Medium Italic / Bold Italic (Apache 2.0, googlefonts/roboto v2.138)
extern const unsigned char g_fontRobotoBold[];
extern const unsigned long long g_fontRobotoBold_size;
extern const unsigned char g_fontRobotoItalic[];
extern const unsigned long long g_fontRobotoItalic_size;
extern const unsigned char g_fontRobotoBoldItalic[];
extern const unsigned long long g_fontRobotoBoldItalic_size;

namespace dw {

namespace fs = std::filesystem;

namespace {

Cli parseCli(int argc, char** argv) {
  Cli c;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : std::string{}; };
    if (a == "--project") c.project = next();
    else if (a == "--screenshot") c.screenshot = next();
    else if (a == "--select") c.select = next();
    else if (a == "--map") c.map = next();
    else if (a == "--show") c.show = next();
    else if (a == "--theme") c.theme = next();
    else if (a == "--export") c.exportKind = next();
    else if (a == "--script") c.script = next();
    else if (a == "--user-data") c.userData = next();
    else if (a == "--lang") c.lang = next();
    else if (a == "--notes") c.notesMode = next();
    else if (a == "--frames") c.frames = std::atoi(next().c_str());
    else if (a == "--exit") c.exitAfter = true;
    else if (a == "--reset-layout") c.resetLayout = true;
    else if (a == "--help" || a == "-h") {
      std::fprintf(stderr,
                   "GM Ledger\n"
                   "  --project <carpeta>        abre un proyecto\n"
                   "  --select <nombre>          selecciona una entidad\n"
                   "  --map <nombre>             activa un mapa\n"
                   "  --show graph,party,player,settings,about,palette,diag\n"
                   "  --theme oscuro|claro|pergamino   --notes edit|preview|split\n"
                   "  --screenshot <png> [--frames N] [--exit]   captura la ventana principal\n"
                   "  --reset-layout             restablece la disposición de paneles\n");
    }
  }
  return c;
}

}  // namespace

bool App::init(int argc, char** argv) {
  cli_ = parseCli(argc, argv);
  if (!cli_.userData.empty()) paths::setUserDataDirOverride(paths::fromUtf8(cli_.userData));
  {
    std::error_code ec;
    std::filesystem::create_directories(paths::userDataDir(), ec);
    const std::string logPath = paths::toUtf8(paths::userDataDir() / "log.txt");
    logger::setLogFile(logPath.c_str());
    logger::info("=== Inicio de sesión ===");
  }
  SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1");
  // IME: la aplicación dibuja la composición (subrayada en el cursor); la lista de candidatos la muestra el sistema
  SDL_SetHint(SDL_HINT_IME_IMPLEMENTED_UI, "composition");
  if (!SDL_Init(SDL_INIT_VIDEO)) {
    logger::error("SDL_Init falló: {}", SDL_GetError());
    return false;
  }
  logger::info("SDL {}.{}.{}", SDL_MAJOR_VERSION, SDL_MINOR_VERSION, SDL_MICRO_VERSION);

  // OpenGL 3.3 core
#if defined(__APPLE__)
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
  const char* glslVersion = "#version 150";
#else
  const char* glslVersion = "#version 330 core";
#endif
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
  SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
  SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
  SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);

  window_ = SDL_CreateWindow("GM Ledger", 1600, 950,
                             SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN);
  if (!window_) {
    logger::error("SDL_CreateWindow falló: {}", SDL_GetError());
    return false;
  }
  glContext_ = SDL_GL_CreateContext(window_);
  if (!glContext_) {
    logger::error("SDL_GL_CreateContext falló: {}", SDL_GetError());
    return false;
  }
  SDL_GL_MakeCurrent(window_, glContext_);
  SDL_GL_SetSwapInterval(1);
  SDL_SetWindowPosition(window_, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
  setWindowIcon();
  SDL_ShowWindow(window_);
  logger::info("OpenGL {} | {}", reinterpret_cast<const char*>(glGetString(GL_VERSION)),
               reinterpret_cast<const char*>(glGetString(GL_RENDERER)));

  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
  io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
  io.ConfigFlags |= ImGuiConfigFlags_ViewportsEnable;
  io.ConfigDpiScaleFonts = true;
  io.ConfigDpiScaleViewports = true;

  const fs::path iniFile = paths::userDataDir() / "layout.ini";
  std::error_code ec;
  bool firstRun = !fs::exists(iniFile, ec);
  if (!firstRun) {  // una disposición guardada por una versión anterior usa otros identificadores de panel: se restablece
    std::ifstream in(iniFile, std::ios::binary);
    const std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (content.find("###") == std::string::npos) firstRun = true;
  }
  iniPath_ = paths::toUtf8(iniFile);
  io.IniFilename = iniPath_.c_str();

  const float scale = SDL_GetWindowDisplayScale(window_);
  ImGui::GetStyle().FontScaleDpi = scale;

  ImGui_ImplSDL3_InitForOpenGL(window_, glContext_);
  ImGui_ImplOpenGL3_Init(glslVersion);
  loadFonts();

  Settings settings = Settings::load();
  workspace_ = std::make_unique<Workspace>(window_, std::move(settings), firstRun, cli_);
  // el estilo base se escala una vez (los tamaños de widgets)
  ImGui::GetStyle().ScaleAllSizes(scale);
  running_ = true;
  return true;
}

void App::loadFonts() {
  ImGuiIO& io = ImGui::GetIO();
  ImFontConfig cfg;
  cfg.FontDataOwnedByAtlas = false;  // los datos viven en el ejecutable
  cfg.OversampleH = 2;
  io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(g_fontRoboto), static_cast<int>(g_fontRoboto_size), 16.0f, &cfg);
  ImFontConfig monoCfg;
  monoCfg.FontDataOwnedByAtlas = false;
  auto addFace = [&](const unsigned char* data, unsigned long long size) {
    ImFontConfig fc;
    fc.FontDataOwnedByAtlas = false;
    fc.OversampleH = 2;
    return io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(data), static_cast<int>(size), 16.0f, &fc);
  };
  fonts::bold = addFace(g_fontRobotoBold, g_fontRobotoBold_size);
  fonts::italic = addFace(g_fontRobotoItalic, g_fontRobotoItalic_size);
  fonts::boldItalic = addFace(g_fontRobotoBoldItalic, g_fontRobotoBoldItalic_size);
  fonts::mono = io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(g_fontCousine), static_cast<int>(g_fontCousine_size), 15.0f, &monoCfg);
}

// Ícono generado en código (sin archivos de imagen): d20 dorado sobre fondo oscuro.
void App::setWindowIcon() {
  constexpr int N = 64;
  SDL_Surface* s = SDL_CreateSurface(N, N, SDL_PIXELFORMAT_RGBA32);
  if (!s) return;
  auto* px = static_cast<unsigned char*>(s->pixels);
  const float cx = N * 0.5f, cy = N * 0.5f;
  for (int y = 0; y < N; ++y)
    for (int x = 0; x < N; ++x) {
      unsigned char* p = px + static_cast<std::size_t>(y) * static_cast<std::size_t>(s->pitch) + static_cast<std::size_t>(x) * 4;
      const float dx = static_cast<float>(x) + 0.5f - cx, dy = static_cast<float>(y) + 0.5f - cy;
      // cuadrado redondeado
      const float rx = std::max(0.0f, std::fabs(dx) - (N * 0.5f - 10)), ry = std::max(0.0f, std::fabs(dy) - (N * 0.5f - 10));
      const bool inside = std::sqrt(rx * rx + ry * ry) <= 9.0f;
      unsigned char r = 0, g = 0, b = 0, a = 0;
      if (inside) {
        r = 30; g = 32; b = 40; a = 255;
        // hexágono (silueta del d20)
        const float ax = std::fabs(dx), ay = std::fabs(dy);
        const float R = 24.0f;
        const bool inHex = ay <= R * 0.866f && ax <= R - ay * 0.5773f;
        const bool inHexInner = ay <= (R - 4) * 0.866f && ax <= (R - 4) - ay * 0.5773f;
        if (inHex && !inHexInner) { r = 224; g = 184; b = 74; }
        else if (inHexInner) {
          // triángulo central
          const bool tri = dy > -11.0f && dy < 12.0f && std::fabs(dx) < (dy + 11.0f) * 0.62f;
          r = tri ? 224 : 44; g = tri ? 184 : 46; b = tri ? 74 : 56;
        }
      }
      p[0] = r; p[1] = g; p[2] = b; p[3] = a;
    }
  SDL_SetWindowIcon(window_, s);
  SDL_DestroySurface(s);
}

void App::updateTitle() {
  std::string title = "GM Ledger " CM_VERSION;
  if (workspace_) title += workspace_->windowTitleSuffix();
  if (title != lastTitle_) {
    SDL_SetWindowTitle(window_, title.c_str());
    lastTitle_ = title;
  }
}

void App::saveScreenshot(const std::string& path) {
  int w = 0, h = 0;
  SDL_GetWindowSizeInPixels(window_, &w, &h);
  std::vector<unsigned char> px(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4);
  glPixelStorei(GL_PACK_ALIGNMENT, 1);
  glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
  // OpenGL entrega la imagen invertida verticalmente
  std::vector<unsigned char> row(static_cast<std::size_t>(w) * 4);
  for (int y = 0; y < h / 2; ++y) {
    unsigned char* a = px.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(w) * 4;
    unsigned char* b = px.data() + static_cast<std::size_t>(h - 1 - y) * static_cast<std::size_t>(w) * 4;
    std::copy(a, a + row.size(), row.begin());
    std::copy(b, b + row.size(), a);
    std::copy(row.begin(), row.end(), b);
  }
  for (std::size_t i = 3; i < px.size(); i += 4) px[i] = 255;
  stbi_write_png(path.c_str(), w, h, 4, px.data(), w * 4);
  logger::info("Captura guardada: {} ({}x{})", path, w, h);
}

void App::loadScript(const std::string& path) {
  std::ifstream in(path);
  std::string line;
  using K = ScriptAction::Kind;
  auto push = [&](K k) -> ScriptAction& {
    script_.emplace_back();
    script_.back().kind = k;
    return script_.back();
  };
  auto wait = [&](int n) { push(K::Wait).n = n; };
  while (std::getline(in, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty() || line[0] == '#') continue;
    std::istringstream ss(line);
    std::string cmd;
    ss >> cmd;
    if (cmd == "wait") {
      int n = 1;
      ss >> n;
      wait(n);
    } else if (cmd == "drag") {  // arrastre con el botón izquierdo: drag x1 y1 x2 y2
      float x1 = 0, y1 = 0, x2 = 0, y2 = 0;
      ss >> x1 >> y1 >> x2 >> y2;
      auto& m = push(K::Move);
      m.x = x1;
      m.y = y1;
      wait(2);
      push(K::Down);
      wait(2);
      for (int k = 1; k <= 6; ++k) {
        auto& mm = push(K::Move);
        mm.x = x1 + (x2 - x1) * static_cast<float>(k) / 6.0f;
        mm.y = y1 + (y2 - y1) * static_cast<float>(k) / 6.0f;
        wait(1);
      }
      push(K::Up);
      wait(2);
    } else if (cmd == "dclick" || cmd == "tclick") {  // doble / triple clic rápido
      float x = 0, y = 0;
      ss >> x >> y;
      auto& m = push(K::Move);
      m.x = x;
      m.y = y;
      wait(2);
      for (int k = 0; k < (cmd == "dclick" ? 2 : 3); ++k) {
        push(K::Down);
        wait(1);
        push(K::Up);
        wait(1);
      }
      wait(2);
    } else if (cmd == "rclick") {  // clic derecho: rclick x y
      float x = 0, y = 0;
      ss >> x >> y;
      auto& m = push(K::Move);
      m.x = x;
      m.y = y;
      wait(2);
      push(K::Down).n = 2;
      wait(2);
      push(K::Up).n = 2;
      wait(3);
    } else if (cmd == "click" || cmd == "ctrlclick" || cmd == "move") {
      float x = 0, y = 0;
      ss >> x >> y;
      auto& m = push(K::Move);
      m.x = x;
      m.y = y;
      wait(2);
      if (cmd == "click" || cmd == "ctrlclick") {
        const bool ctrl = cmd == "ctrlclick";
        if (ctrl) {
          auto& d = push(K::KeyDown);
          d.key = SDLK_LCTRL;
          d.mods = SDL_KMOD_CTRL;
          wait(2);
        }
        push(K::Down);
        wait(2);
        push(K::Up);
        wait(2);
        if (ctrl) {
          auto& u = push(K::KeyUp);
          u.key = SDLK_LCTRL;
          u.mods = 0;
          wait(2);
        }
      }
    } else if (cmd == "type") {
      std::string rest;
      std::getline(ss, rest);
      if (!rest.empty() && rest[0] == ' ') rest.erase(0, 1);
      push(K::Text).text = rest;
      wait(2);
    } else if (cmd == "preedit") {  // composición de IME en curso (sin texto = termina)
      std::string rest;
      std::getline(ss, rest);
      if (!rest.empty() && rest[0] == ' ') rest.erase(0, 1);
      push(K::Preedit).text = rest;
      wait(2);
    } else if (cmd == "key") {
      std::string spec;
      ss >> spec;
      unsigned mods = 0;
      unsigned key = 0;
      std::size_t pos = 0;
      while (true) {
        const std::size_t plus = spec.find('+', pos);
        std::string tok = spec.substr(pos, plus == std::string::npos ? std::string::npos : plus - pos);
        for (auto& ch : tok) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        if (tok == "ctrl") mods |= SDL_KMOD_CTRL;
        else if (tok == "shift") mods |= SDL_KMOD_SHIFT;
        else if (tok == "alt") mods |= SDL_KMOD_ALT;
        else if (tok == "enter") key = SDLK_RETURN;
        else if (tok == "backspace") key = SDLK_BACKSPACE;
        else if (tok == "tab") key = SDLK_TAB;
        else if (tok == "escape" || tok == "esc") key = SDLK_ESCAPE;
        else if (tok == "up") key = SDLK_UP;
        else if (tok == "down") key = SDLK_DOWN;
        else if (tok == "left") key = SDLK_LEFT;
        else if (tok == "right") key = SDLK_RIGHT;
        else if (tok == "home") key = SDLK_HOME;
        else if (tok == "end") key = SDLK_END;
        else if (tok == "delete") key = SDLK_DELETE;
        else if (tok.size() == 1) key = static_cast<unsigned>(tok[0]);
        if (plus == std::string::npos) break;
        pos = plus + 1;
      }
      auto& d = push(K::KeyDown);
      d.key = key;
      d.mods = mods;
      wait(2);
      auto& u = push(K::KeyUp);
      u.key = key;
      u.mods = mods;
      wait(2);
    } else if (cmd == "shot") {
      std::string p;
      ss >> p;
      push(K::Shot).text = p;
      wait(2);
    } else if (cmd == "ui") {  // comando de alto nivel para el espacio de trabajo (ver Workspace::enqueueTestCommand)
      std::string rest;
      std::getline(ss, rest);
      if (!rest.empty() && rest[0] == ' ') rest.erase(0, 1);
      push(K::Ui).text = rest;
      wait(2);
    } else if (cmd == "exit") {
      push(K::Quit);
    }
  }
}

void App::scriptTick() {
  if (script_.empty()) return;
  ImGui::GetIO().AddFocusEvent(true);  // sin robar el foco real del sistema
  if (scriptWait_ > 0) {
    --scriptWait_;
    return;
  }
  const SDL_WindowID wid = SDL_GetWindowID(window_);
  while (!script_.empty()) {
    const ScriptAction a = script_.front();
    script_.pop_front();
    using K = ScriptAction::Kind;
    SDL_Event e;
    SDL_zero(e);
    switch (a.kind) {
      case K::Wait: scriptWait_ = std::max(0, a.n - 1); return;
      case K::Move:
        e.type = SDL_EVENT_MOUSE_MOTION;
        e.motion.windowID = wid;
        e.motion.x = a.x;
        e.motion.y = a.y;
        SDL_PushEvent(&e);
        break;
      case K::Down:
      case K::Up: {
        float mx = 0, my = 0;
        SDL_GetMouseState(&mx, &my);
        e.type = a.kind == K::Down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
        e.button.windowID = wid;
        e.button.button = a.n == 2 ? SDL_BUTTON_RIGHT : SDL_BUTTON_LEFT;
        e.button.down = a.kind == K::Down;
        e.button.clicks = 1;
        e.button.x = ImGui::GetIO().MousePos.x;
        e.button.y = ImGui::GetIO().MousePos.y;
        SDL_PushEvent(&e);
        break;
      }
      case K::KeyDown:
      case K::KeyUp:
        e.type = a.kind == K::KeyDown ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        e.key.windowID = wid;
        e.key.key = a.key;
        e.key.scancode = SDL_GetScancodeFromKey(a.key, nullptr);
        e.key.mod = static_cast<SDL_Keymod>(a.mods);
        e.key.down = a.kind == K::KeyDown;
        SDL_PushEvent(&e);
        break;
      case K::Text: {
        SDL_Event t;
        SDL_zero(t);
        t.type = SDL_EVENT_TEXT_INPUT;
        t.text.windowID = wid;
        static std::string keep;  // el evento apunta al texto: debe vivir hasta procesarse
        keep = a.text;
        t.text.text = keep.c_str();
        SDL_PushEvent(&t);
        break;
      }
      case K::Preedit: {
        SDL_Event t;
        SDL_zero(t);
        t.type = SDL_EVENT_TEXT_EDITING;
        t.edit.windowID = wid;
        static std::string keepPre;
        keepPre = a.text;
        t.edit.text = keepPre.c_str();
        t.edit.start = 0;
        t.edit.length = static_cast<Sint32>(keepPre.size());
        SDL_PushEvent(&t);
        break;
      }
      case K::Shot: pendingShot_ = a.text; break;
      case K::Ui: workspace_->enqueueTestCommand(a.text); break;
      case K::Quit: running_ = false; break;
    }
  }
}

void App::run() {
  if (!cli_.script.empty()) loadScript(cli_.script);
  logger::startWatchdog();
  while (running_) {
    logger::heartbeat();
    logger::trace("App: eventos");
    scriptTick();
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
      ImGui_ImplSDL3_ProcessEvent(&e);
      if (e.type == SDL_EVENT_TEXT_EDITING) ui::richSetPreedit(e.edit.text);
      else if (e.type == SDL_EVENT_TEXT_INPUT || e.type == SDL_EVENT_WINDOW_FOCUS_LOST) ui::richSetPreedit("");
      if (e.type == SDL_EVENT_QUIT) running_ = false;
      if (e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && e.window.windowID == SDL_GetWindowID(window_)) running_ = false;
      if (e.type == SDL_EVENT_DROP_FILE && e.drop.data) {
        const fs::path p = paths::fromUtf8(e.drop.data);
        std::error_code ec;
        if (fs::is_directory(p, ec) && fs::exists(p / "campaign.yaml", ec)) workspace_->postDialogResult(DialogPurpose::OpenProject, e.drop.data);
        else if (fs::is_regular_file(p, ec)) workspace_->postDialogResult(DialogPurpose::NewMapImage, e.drop.data);
      }
    }
    if (workspace_->wantsQuit()) running_ = false;
    if (SDL_GetWindowFlags(window_) & SDL_WINDOW_MINIMIZED) {
      SDL_Delay(50);
      continue;
    }

    logger::trace("App: NewFrame");
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();
    logger::trace("App: Workspace::frame");
    workspace_->frame();
    updateTitle();
    logger::trace("App: ImGui::Render");
    ImGui::Render();
    logger::trace("App: dibujo OpenGL");

    ImGuiIO& io = ImGui::GetIO();
    glViewport(0, 0, static_cast<int>(io.DisplaySize.x * io.DisplayFramebufferScale.x),
               static_cast<int>(io.DisplaySize.y * io.DisplayFramebufferScale.y));
    glClearColor(0.10f, 0.10f, 0.12f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

    if (!pendingShot_.empty()) {
      saveScreenshot(pendingShot_);
      pendingShot_.clear();
    }
    std::string shot;
    if (workspace_->takeScreenshotRequest(shot)) {
      saveScreenshot(shot);
      if (cli_.exitAfter) running_ = false;
    }

    if (io.ConfigFlags & ImGuiConfigFlags_ViewportsEnable) {
      SDL_Window* backupWindow = SDL_GL_GetCurrentWindow();
      SDL_GLContext backupContext = SDL_GL_GetCurrentContext();
      ImGui::UpdatePlatformWindows();
      ImGui::RenderPlatformWindowsDefault();
      SDL_GL_MakeCurrent(backupWindow, backupContext);
    }
    logger::trace("App: SwapWindow");
    SDL_GL_SwapWindow(window_);
  }
}

void App::shutdown() {
  workspace_.reset();  // guarda proyecto y ajustes; libera texturas mientras el contexto GL existe
  if (ImGui::GetCurrentContext()) {
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
  }
  if (glContext_) SDL_GL_DestroyContext(glContext_);
  if (window_) SDL_DestroyWindow(window_);
  SDL_Quit();
  glContext_ = nullptr;
  window_ = nullptr;
}

}  // namespace dw
