#include "ui/Workspace.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <mutex>

#include "imgui_internal.h"
#include "imgui.h"
#include "misc/cpp/imgui_stdlib.h"
#include "tools/Exporter.h"
#include "ui/Theme.h"
#include "util/Log.h"

#include <chrono>
#include <thread>
#include "util/Paths.h"
#include "util/Text.h"
#include "i18n/I18n.h"

namespace dw {

namespace fs = std::filesystem;

namespace {

// ------------------------------------------------------------------------------------------ diálogos del sistema

std::mutex g_dialogMutex;
std::vector<std::pair<DialogPurpose, std::string>> g_dialogResults;

void SDLCALL dialogCallback(void* userdata, const char* const* filelist, int /*filter*/) {
  if (!filelist || !filelist[0]) return;  // error o cancelado
  const auto purpose = static_cast<DialogPurpose>(reinterpret_cast<std::intptr_t>(userdata));
  std::lock_guard lock(g_dialogMutex);
  g_dialogResults.emplace_back(purpose, std::string(filelist[0]));
}

// ------------------------------------------------------------------------------------------ procesos externos (PDF)

int runProcess(const std::vector<std::string>& args, std::string& error) {
  std::vector<const char*> argv;
  for (const auto& a : args) argv.push_back(a.c_str());
  argv.push_back(nullptr);
  SDL_Process* proc = SDL_CreateProcess(argv.data(), false);
  if (!proc) {
    error = std::string(i18n::tr("No se pudo ejecutar '")) + args[0] + i18n::tr("' (¿está instalado y en el PATH?): ") + SDL_GetError();
    return -1;
  }
  int exitCode = -1;
  SDL_WaitProcess(proc, true, &exitCode);
  SDL_DestroyProcess(proc);
  if (exitCode != 0) error = "'" + args[0] + "' terminó con código " + std::to_string(exitCode);
  return exitCode;
}

struct KeySpec {
  bool ctrl = false, shift = false, alt = false;
  ImGuiKey key = ImGuiKey_None;
};

KeySpec parseChord(const std::string& spec) {
  KeySpec k;
  std::size_t start = 0;
  while (start <= spec.size()) {
    std::size_t plus = spec.find('+', start);
    if (plus == std::string::npos) plus = spec.size();
    const std::string tok = spec.substr(start, plus - start);
    start = plus + 1;
    const std::string l = text::foldAscii(tok);
    if (l == "ctrl" || l == "control") k.ctrl = true;
    else if (l == "shift") k.shift = true;
    else if (l == "alt") k.alt = true;
    else if (l.size() == 1 && l[0] >= 'a' && l[0] <= 'z') k.key = static_cast<ImGuiKey>(ImGuiKey_A + (l[0] - 'a'));
    else if (l.size() == 1 && l[0] >= '0' && l[0] <= '9') k.key = static_cast<ImGuiKey>(ImGuiKey_0 + (l[0] - '0'));
    else if (l.size() >= 2 && l[0] == 'f' && std::isdigit(static_cast<unsigned char>(l[1])))
      k.key = static_cast<ImGuiKey>(ImGuiKey_F1 + (std::atoi(l.c_str() + 1) - 1));
    else if (l == "left") k.key = ImGuiKey_LeftArrow;
    else if (l == "right") k.key = ImGuiKey_RightArrow;
    else if (l == "up") k.key = ImGuiKey_UpArrow;
    else if (l == "down") k.key = ImGuiKey_DownArrow;
    else if (l == "enter") k.key = ImGuiKey_Enter;
    else if (l == "escape" || l == "esc") k.key = ImGuiKey_Escape;
    else if (l == "delete" || l == "supr") k.key = ImGuiKey_Delete;
    else if (l == "space") k.key = ImGuiKey_Space;
    else if (l == "tab") k.key = ImGuiKey_Tab;
  }
  return k;
}

}  // namespace

// ------------------------------------------------------------------------------------------ ciclo de vida

Workspace::Workspace(SDL_Window* window, Settings settings, bool defaultLayout, const Cli& cli)
    : window_(window), settings_(std::move(settings)), cli_(cli), defaultLayoutPending_(defaultLayout || cli.resetLayout) {
  if (!cli_.theme.empty()) settings_.theme = cli_.theme;
  // --lang solo vale para esta ejecución (no se guarda); sin él se usa el ajuste del usuario ("auto" = idioma del sistema)
  i18n::setLanguage(!cli_.lang.empty() ? i18n::fromCode(cli_.lang, i18n::Lang::Es)
                    : settings_.language == "auto" ? i18n::detectSystemLanguage()
                                                   : i18n::fromCode(settings_.language, i18n::Lang::Es));
  applyTheme();
  std::string err;
  if (!cli_.project.empty()) {
    const fs::path root = paths::fromUtf8(cli_.project);
    if (!openProject(root, err)) openError_ = err;
  } else if (!settings_.lastProject.empty() && fs::exists(paths::fromUtf8(settings_.lastProject) / "campaign.yaml")) {
    if (!openProject(paths::fromUtf8(settings_.lastProject), err)) openError_ = err;
  }
}

Workspace::~Workspace() {
  if (exportFuture_.valid()) exportFuture_.wait();
  project_.reset();
  settings_.save();
}

void Workspace::applyTheme() {
  theme::apply(settings_.theme);
  ImGui::GetStyle().FontScaleMain = settings_.uiScale;
}

// "auto" sigue el idioma del sistema (inglés si el sistema está en inglés; español en cualquier otro caso)
void Workspace::applyLanguage() {
  const i18n::Lang lang =
      settings_.language == "auto" ? i18n::detectSystemLanguage() : i18n::fromCode(settings_.language, i18n::Lang::Es);
  i18n::setLanguage(lang);
  settings_.save();
}

bool Workspace::openProject(const fs::path& root, std::string& error) {
  closeProject();
  auto p = Project::open(root, error);
  if (!p) return false;
  project_ = std::move(p);
  images_.setRoot(project_->root());
  settings_.addRecent(paths::toUtf8(project_->root()));
  settings_.save();
  selected_.clear();
  activeMap_.clear();
  history_.clear();
  histPos_ = -1;
  graph_ = GraphState{};
  encounter_ = EncounterState{};
  mapView_ = MapViewState{};
  playerView_ = MapViewState{};
  notes_ = NotesState{};
  sheet_ = SheetState{};
  openError_.clear();
  if (!project_->warnings().empty()) setStatus(std::to_string(project_->warnings().size()) + TR(" avisos al abrir (ver Diagnóstico)"), true);
  return true;
}

bool Workspace::createProject(const fs::path& root, std::string& error) {
  closeProject();
  auto p = Project::create(root, paths::toUtf8(root.filename()), error);
  if (!p) return false;
  project_ = std::move(p);
  images_.setRoot(project_->root());
  settings_.addRecent(paths::toUtf8(project_->root()));
  settings_.save();
  selected_.clear();
  activeMap_.clear();
  history_.clear();
  histPos_ = -1;
  graph_ = GraphState{};
  encounter_ = EncounterState{};
  mapView_ = MapViewState{};
  playerView_ = MapViewState{};
  openError_.clear();
  return true;
}

void Workspace::closeProject() {
  if (!project_) return;
  project_.reset();  // guarda lo pendiente
  images_.clear();
}

void Workspace::setStatus(const std::string& msg, bool error) {
  status_ = msg;
  statusError_ = error;
  statusUntil_ = ImGui::GetTime() + (error ? 10.0 : 5.0);
}

// Abre una ventana de panel; si se pidió llevarla al frente, lo hace justo antes de crearla (así la pestaña se selecciona).
bool Workspace::beginPanel(const char* name, bool* open, ImGuiWindowFlags flags) {
  if (!focusRequest_.empty() && focusRequest_ == name && frameCounter_ >= 4) {
    logger::info("Foco: {} (frame {})", name, frameCounter_);
    ImGui::SetNextWindowFocus();
    focusRequest_.clear();
  }
  return ImGui::Begin(i18n::winTitle(name), open, flags);
}

void Workspace::postDialogResult(DialogPurpose purpose, std::string path) {
  std::lock_guard lock(g_dialogMutex);
  g_dialogResults.emplace_back(purpose, std::move(path));
}

bool Workspace::takeScreenshotRequest(std::string& path) {
  if (!screenshotRequested_) return false;
  screenshotRequested_ = false;
  path = cli_.screenshot;
  screenshotDone_ = true;
  return true;
}

// ------------------------------------------------------------------------------------------ diálogos

void Workspace::requestFolder(DialogPurpose purpose, const char* /*title*/) {
  std::string def;
  if (!settings_.lastProject.empty()) def = paths::toUtf8(paths::fromUtf8(settings_.lastProject).parent_path());
  SDL_ShowOpenFolderDialog(dialogCallback, reinterpret_cast<void*>(static_cast<std::intptr_t>(purpose)), window_,
                           def.empty() ? nullptr : def.c_str(), false);
}

void Workspace::requestImage(DialogPurpose purpose) {
  static const SDL_DialogFileFilter filters[] = {{"Imágenes", "png;jpg;jpeg;bmp;tga;gif"}, {"Todos los archivos", "*"}};
  SDL_ShowOpenFileDialog(dialogCallback, reinterpret_cast<void*>(static_cast<std::intptr_t>(purpose)), window_, filters, 2,
                         nullptr, false);
}

void Workspace::pollDialogs() {
  std::vector<std::pair<DialogPurpose, std::string>> results;
  {
    std::lock_guard lock(g_dialogMutex);
    results.swap(g_dialogResults);
  }
  for (auto& [purpose, path] : results) handleDialog(purpose, path);
}

void Workspace::handleDialog(DialogPurpose purpose, const std::string& path) {
  std::string err;
  switch (purpose) {
    case DialogPurpose::OpenProject:
      if (!openProject(paths::fromUtf8(path), err)) {
        openError_ = err;
        setStatus(err, true);
      }
      break;
    case DialogPurpose::NewProject:
      if (!createProject(paths::fromUtf8(path), err)) {
        openError_ = err;
        setStatus(err, true);
      } else {
        setStatus(TR("Proyecto creado en ") + path);
      }
      break;
    case DialogPurpose::PickPortrait:
      if (project_) {
        if (const Entity* e = selectedEntity()) {
          const std::string rel = project_->importAsset(paths::fromUtf8(path), err);
          if (rel.empty()) {
            setStatus(err, true);
          } else {
            Entity copy = *e;
            copy.portrait = rel;
            images_.invalidate(rel);
            project_->editEntity(copy);
            project_->sealMerge();
          }
        }
      }
      break;
    case DialogPurpose::NewMapImage:
      if (project_) createMapFromImage(path);
      break;
    case DialogPurpose::InsertImage:
      if (project_ && selectedEntity()) {
        const std::string rel = project_->importAsset(paths::fromUtf8(path), err);
        if (rel.empty()) setStatus(err, true);
        else richInsertImage(rel);
      }
      break;
    default: break;
  }
}

void Workspace::exportBook(bool pdf) {
  if (!project_) return;
  BookOptions opt;
  opt.imagePrefix = "../";
  const std::string md = buildBookMarkdown(*project_, opt);
  const std::string slug = text::slugify(project_->name());
  project_->writeText("export/" + slug + ".md", md);
  project_->store().flush();
  if (!pdf) {
    setStatus(TR("Libro exportado a export/") + slug + ".md");
    return;
  }
  if (exportFuture_.valid() && exportFuture_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
    setStatus(TR("Ya hay una exportación en curso"), true);
    return;
  }
  const fs::path root = project_->root();
  std::string tmpl = settings_.pdfTemplate;
  if (tmpl.empty()) {
    for (const fs::path& cand : {root / "Pdf" / "plantilla.typ", root.parent_path() / "Pdf" / "plantilla.typ", root.parent_path() / "Data" / "Pdf" / "plantilla.typ"}) {
      std::error_code ec;
      if (fs::exists(cand, ec)) {
        tmpl = paths::toUtf8(cand);
        break;
      }
    }
  }
  const std::string title = project_->name();
  setStatus(TR("Generando PDF…"));
  exportFuture_ = std::async(std::launch::async, [root, slug, tmpl, title]() -> std::string {
    const fs::path dir = root / "export";
    std::string err;
    std::vector<std::string> pandoc = {"pandoc", paths::toUtf8(dir / (slug + ".md")), "-f", "markdown-smart", "-t",
                                       "typst", "-s", "--toc", "--toc-depth=2", "-V", "lang=es", "-V", "title=" + title,
                                       "-o", paths::toUtf8(dir / (slug + ".typ"))};
    if (!tmpl.empty()) {
      std::error_code ec;
      fs::copy_file(paths::fromUtf8(tmpl), dir / "plantilla.typ", fs::copy_options::overwrite_existing, ec);
      pandoc.push_back("-V");
      pandoc.push_back("template=plantilla.typ");
      pandoc.push_back("-V");
      pandoc.push_back("columns=2");
    }
    if (runProcess(pandoc, err) != 0) return "PDF: " + err;
    std::vector<std::string> typst = {"typst", "compile", "--root", paths::toUtf8(root), paths::toUtf8(dir / (slug + ".typ")),
                                      paths::toUtf8(dir / (slug + ".pdf"))};
    if (runProcess(typst, err) != 0) return "PDF: " + err;
    return std::string(i18n::tr("PDF generado: export/")) + slug + ".pdf";
  });
}

// ------------------------------------------------------------------------------------------ selección

const Entity* Workspace::selectedEntity() const {
  return project_ && !selected_.empty() ? project_->index().find(selected_) : nullptr;
}

void Workspace::select(const std::string& id, bool pushHistory) {
  if (!project_) return;
  const Entity* e = project_->index().find(id);
  if (!e) return;
  logger::info("Seleccionar '{}' ({}){}", id, e->type, pushHistory ? "" : " [sin historial]");
  selected_ = id;
  if (e->type == "map") activeMap_ = id;
  if (pushHistory) {
    if (histPos_ >= 0 && histPos_ < static_cast<int>(history_.size()) && history_[static_cast<std::size_t>(histPos_)] == id) return;
    history_.resize(static_cast<std::size_t>(histPos_ + 1));
    history_.push_back(id);
    histPos_ = static_cast<int>(history_.size()) - 1;
    if (history_.size() > 200) {
      history_.erase(history_.begin());
      --histPos_;
    }
  }
}

void Workspace::open(const std::string& id) {
  logger::info("Abrir entidad '{}'", id);
  select(id);
  const Entity* e = selectedEntity();
  if (!e) return;
  focusRequest_ = e->type == "map" ? "Mapa" : "Notas";
  if (e->type == "map") showMap_ = true;
  else showNotes_ = true;
}

void Workspace::goBack() {
  while (histPos_ > 0) {
    --histPos_;
    const std::string& id = history_[static_cast<std::size_t>(histPos_)];
    if (project_->index().find(id)) {
      select(id, false);
      return;
    }
  }
}

void Workspace::goForward() {
  while (histPos_ + 1 < static_cast<int>(history_.size())) {
    ++histPos_;
    const std::string& id = history_[static_cast<std::size_t>(histPos_)];
    if (project_->index().find(id)) {
      select(id, false);
      return;
    }
  }
}

ui::MarkdownCtx Workspace::markdownCtx() {
  ui::MarkdownCtx ctx;
  ctx.index = &project_->index();
  ctx.images = &images_;
  // Los clics ocurren en pleno dibujado de un panel: cambiar selección/ventanas ahí invalida lo que se está dibujando.
  // Por eso solo se encolan y se ejecutan al inicio del siguiente frame.
  ctx.openEntity = [this](const std::string& id) { deferredActions_.push_back([this, id] { open(id); }); };
  ctx.createEntity = [this](const std::string& name) { deferredActions_.push_back([this, name] { createEntityPrompt(name); }); };
  ctx.openUrl = [this](const std::string& url) {
    if (url.rfind("http://", 0) != 0 && url.rfind("https://", 0) != 0) return;
    deferredActions_.push_back([url] {
      // el shell de Windows puede tardar en responder: nunca en el hilo de la UI
      std::thread([url] { SDL_OpenURL(url.c_str()); }).detach();
    });
  };
  return ctx;
}

void Workspace::createEntityPrompt(const std::string& name) {
  pendingCreateName_ = name;
  nav_.newName = name;
  openCreatePopup_ = true;
}

// ------------------------------------------------------------------------------------------ atajos

bool Workspace::chordPressed(const std::string& action) const {
  const KeySpec k = parseChord(settings_.shortcut(action));
  if (k.key == ImGuiKey_None) return false;
  const ImGuiIO& io = ImGui::GetIO();
  if (io.KeyCtrl != k.ctrl || io.KeyShift != k.shift || io.KeyAlt != k.alt) return false;
  return ImGui::IsKeyPressed(k.key, false);
}

void Workspace::handleShortcuts() {
  if (!project_) return;
  const ImGuiIO& io = ImGui::GetIO();
  if (chordPressed("save")) {
    project_->flush(false);
    setStatus(TR("Guardado"));
  }
  if (chordPressed("palette")) {
    palette_.open = true;
    palette_.justOpened = true;
    palette_.query.clear();
    palette_.sel = 0;
  }
  if (chordPressed("new_entity")) openCreatePopup_ = true;
  if (!io.WantTextInput) {
    if (chordPressed("undo")) project_->undo();
    if (chordPressed("redo") || (io.KeyCtrl && io.KeyShift && !io.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_Z, false)))
      project_->redo();
    // Ctrl+←/→ por defecto; Alt+←/→ sigue funcionando como alternativa
    const bool altNav = io.KeyAlt && !io.KeyCtrl && !io.KeyShift;
    if (chordPressed("back") || (altNav && ImGui::IsKeyPressed(ImGuiKey_LeftArrow, false))) goBack();
    if (chordPressed("forward") || (altNav && ImGui::IsKeyPressed(ImGuiKey_RightArrow, false))) goForward();
    if (chordPressed("toggle_preview")) notes_.mode = (notes_.mode + 1) % 4;
  }
}

// ------------------------------------------------------------------------------------------ frame

void Workspace::update() {
  images_.update();
  // comandos de prueba a nivel espacio de trabajo (los 'rich.*' los consume el editor visual)
  if (project_ && !testCmds_.empty()) {
    const std::string cmd = testCmds_.front();
    if (cmd.rfind("select ", 0) == 0) {
      const Resolution r = project_->index().resolve(cmd.substr(7));
      if (r.kind == Resolution::Kind::Unique) open(r.id);
      testCmds_.pop_front();
    } else if (cmd.rfind("hang ", 0) == 0) {  // prueba del perro guardián: bloquea el frame N ms
      logger::trace("Workspace: prueba de cuelgue (ui hang)");
      std::this_thread::sleep_for(std::chrono::milliseconds(std::atoi(cmd.c_str() + 5)));
      testCmds_.pop_front();
    } else if (cmd.rfind("mode ", 0) == 0) {
      const std::string m = cmd.substr(5);
      notes_.mode = m == "markdown" ? 0 : m == "read" ? 1 : m == "split" ? 2 : 3;
      testCmds_.pop_front();
    } else if (cmd.rfind("clip ", 0) == 0) {  // `ui clip texto con \n` deja ese texto en el portapapeles
      std::string t = cmd.substr(5);
      for (std::size_t at = 0; (at = t.find("\\n", at)) != std::string::npos;) t.replace(at, 2, "\n");
      ImGui::SetClipboardText(t.c_str());
      testCmds_.pop_front();
    } else if (cmd.rfind("map.view ", 0) == 0) {  // `ui map.view <zoom> <x> <y>`: centra el mapa en (x, y) píxeles con ese zoom
      float z = 1, x = 0, y = 0;
      std::sscanf(cmd.c_str() + 9, "%f %f %f", &z, &x, &y);
      mapView_.needFit = false;
      mapView_.fitFrames = 0;
      mapView_.zoom = std::clamp(z, 0.02f, 40.0f);
      mapView_.panX = mapView_.canvasSize.x * 0.5f - x * mapView_.zoom;
      mapView_.panY = mapView_.canvasSize.y * 0.5f - y * mapView_.zoom;
      testCmds_.pop_front();
    } else if (cmd.rfind("map.paint ", 0) == 0 || cmd.rfind("map.fill ", 0) == 0) {
      // `ui map.paint <col> <fila> [bioma] [elemento]` / `ui map.fill ...`: usa el pincel o el relleno sin ratón
      const bool fill = cmd.rfind("map.fill ", 0) == 0;
      int c = 0, r = 0;
      char b = 0, f = 0;
      const int n = std::sscanf(cmd.c_str() + (fill ? 9 : 10), "%d %d %c %c", &c, &r, &b, &f);
      if (n >= 3) mapView_.hexBiome = b;
      if (n >= 4) mapView_.hexFeature = f;
      mapView_.tool = fill ? MapViewState::Tool::Fill : MapViewState::Tool::Terrain;
      hexApplyTool(activeMap_, c, r);
      project_->sealMerge();
      mapView_.hexPainting = false;
      testCmds_.pop_front();
    } else if (cmd.rfind("map.zones ", 0) == 0) {  // `ui map.zones all|none|<id>`: muestra u oculta zonas de influencia
      const std::string z = cmd.substr(10);
      const MapDoc* md = activeMap_.empty() ? nullptr : project_->mapDoc(activeMap_);
      if (md) {
        mapView_.zoneMap = activeMap_;
        mapView_.zoneOn.clear();
        for (const MapZone& mz : md->hex.zones)
          if (z == "all" || z == mz.id) mapView_.zoneOn.insert(mz.id);
        mapView_.showZones = !mapView_.zoneOn.empty();
      }
      testCmds_.pop_front();
    } else if (cmd.rfind("map.hover ", 0) == 0) {  // `ui map.hover <col> <fila>` (o `off`)
      int c = -1, r = -1;
      if (std::sscanf(cmd.c_str() + 10, "%d %d", &c, &r) != 2) c = r = -1;
      mapView_.testHoverCol = c;
      mapView_.testHoverRow = r;
      testCmds_.pop_front();
    } else if (cmd.rfind("map.dg ", 0) == 0) {
      // `ui map.dg floor|erase|door|object|rmobj|fill <col> <fila> [suelo|objeto|fx fy]`: aplica el editor de planos de mazmorra sin ratón
      char kind[16] = {};
      int c = 0, r = 0;
      char arg[48] = {};
      float fx = 0.5f, fy = 0.5f;
      std::sscanf(cmd.c_str() + 7, "%15s %d %d %47s", kind, &c, &r, arg);
      using M = MapViewState::DgMode;
      const std::string k = kind;
      mapView_.tool = k == "fill" ? MapViewState::Tool::Fill : MapViewState::Tool::Terrain;
      mapView_.dgMode = k == "erase" ? M::Erase : k == "door" ? M::Door : k == "object" ? M::Object : k == "rmobj" ? M::RemoveObject : M::Floor;
      if (k == "floor" || k == "fill") {
        if (arg[0]) mapView_.dgFloor = std::atoi(arg);
      } else if (k == "object" && arg[0]) {
        mapView_.dgObj = arg;
      } else if (k == "door") {
        std::sscanf(cmd.c_str() + 7, "%*s %*d %*d %f %f", &fx, &fy);
      }
      dungeonApplyTool(activeMap_, c, r, fx, fy, true);
      project_->sealMerge();
      mapView_.hexPainting = false;
      mapView_.dgStrokeZone = -1;
      testCmds_.pop_front();
    } else if (cmd.rfind("map.tool ", 0) == 0) {  // `ui map.tool terrain|fill|select|pin`
      const std::string t = cmd.substr(9);
      using T = MapViewState::Tool;
      mapView_.tool = t == "terrain" ? T::Terrain : t == "fill" ? T::Fill : t == "pin" ? T::Pin : T::Select;
      testCmds_.pop_front();
    } else if (cmd.rfind("rich.", 0) != 0) {
      logger::warn("comando de prueba desconocido: {}", cmd);
      testCmds_.pop_front();
    }
  }
  if (project_) project_->update();
  pollDialogs();
  if (exportFuture_.valid() && exportFuture_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    const std::string r = exportFuture_.get();
    setStatus(r, r.rfind("PDF:", 0) == 0);
    logger::info("{}", r);
    if (cli_.exportKind == "pdf") quit_ = true;
  }
}

void Workspace::applyCli() {
  if (cliApplied_ || !project_) return;
  cliApplied_ = true;
  auto findByName = [&](const std::string& name) -> std::string {
    const Resolution r = project_->index().resolve(name);
    if (r.kind == Resolution::Kind::Unique) return r.id;
    if (r.kind == Resolution::Kind::Ambiguous) return r.candidates.front();
    return {};
  };
  if (!cli_.select.empty()) {
    const std::string id = findByName(cli_.select);
    if (!id.empty()) open(id);
  }
  if (!cli_.map.empty()) {
    const std::string id = findByName(cli_.map);
    if (!id.empty()) {
      activeMap_ = id;
      focusRequest_ = "Mapa";
    }
  }
  if (cli_.exportKind == "md" || cli_.exportKind == "pdf") {
    exportBook(cli_.exportKind == "pdf");
    if (cli_.exportKind == "md") quit_ = true;  // el PDF termina cuando el hilo de exportación acaba (ver update())
  }
  if (!cli_.notesMode.empty()) notes_.mode = cli_.notesMode == "edit" ? 0 : cli_.notesMode == "preview" ? 1 : cli_.notesMode == "split" ? 2 : 3;
  const std::string& s = cli_.show;
  auto has = [&](const char* w) { return s.find(w) != std::string::npos; };
  if (has("player")) showPlayer_ = true;
  if (has("settings")) showSettings_ = true;
  if (has("about")) showAbout_ = true;
  if (has("diag")) showDiag_ = true;
  if (has("palette")) {
    palette_.open = true;
    palette_.justOpened = true;
  }
  if (has("graph")) focusRequest_ = "Grafo";
  if (has("party")) focusRequest_ = "Party";
  if (has("initiative")) focusRequest_ = "Iniciativa";
}

void Workspace::frame() {
  logger::trace("Workspace: update");
  if (!deferredActions_.empty()) {
    auto actions = std::move(deferredActions_);
    deferredActions_.clear();
    for (auto& a : actions) a();
  }
  update();
  applyCli();
  ++frameCounter_;

  logger::trace("Workspace: menú");
  drawMenuBar();
  if (!project_) {
    drawWelcome();
  } else {
    drawStatusBar();
    drawDockHost();
    handleShortcuts();
    if (showNavigator_) {
      logger::trace("Workspace: drawNavigator");
      drawNavigator();
    }
    if (showSheet_) {
      logger::trace("Workspace: drawSheet");
      drawSheet();
    }
    if (showNotes_) {
      logger::trace("Workspace: drawNotes");
      drawNotes();
    }
    if (showRelations_) {
      logger::trace("Workspace: drawRelations");
      drawRelations();
    }
    if (showMap_) {
      logger::trace("Workspace: drawMapPanel");
      drawMapPanel();
    }
    if (showParty_) {
      logger::trace("Workspace: drawParty");
      drawParty();
    }
    if (showInitiative_) {
      logger::trace("Workspace: drawInitiative");
      drawInitiative();
    }
    if (showGraph_) {
      logger::trace("Workspace: drawGraph");
      drawGraph();
    }
    if (showPlayer_) {
      logger::trace("Workspace: drawPlayerView");
      drawPlayerView();
    }
    drawPalette();

    // popup: crear entidad
    if (openCreatePopup_) {
      ImGui::OpenPopup(i18n::winTitle("Nueva entidad"));
      openCreatePopup_ = false;
    }
    ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 24, 0));
    if (ImGui::BeginPopupModal(i18n::winTitle("Nueva entidad"), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
      const auto& types = entityTypes();
      if (ImGui::BeginCombo(TR("Tipo"), TR(types[static_cast<std::size_t>(nav_.newType)].label))) {
        for (std::size_t i = 0; i < types.size(); ++i)
          if (ImGui::Selectable(TR(types[i].label), static_cast<int>(i) == nav_.newType)) nav_.newType = static_cast<int>(i);
        ImGui::EndCombo();
      }
      if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
      const bool enter = ImGui::InputText(TR("Nombre"), &nav_.newName, ImGuiInputTextFlags_EnterReturnsTrue);
      const bool ok = !text::trim(nav_.newName).empty();
      ImGui::BeginDisabled(!ok);
      if (ImGui::Button(TR("Crear")) || (enter && ok)) {
        const std::string id = project_->createEntity(types[static_cast<std::size_t>(nav_.newType)].id, nav_.newName);
        nav_.newName.clear();
        open(id);
        ImGui::CloseCurrentPopup();
      }
      ImGui::EndDisabled();
      ImGui::SameLine();
      if (ImGui::Button(TR("Cancelar")) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
      ImGui::EndPopup();
    }

    // popup: nuevo mapa hexagonal
    if (openHexPopup_) {
      ImGui::OpenPopup(i18n::winTitle("Nuevo mapa hexagonal"));
      openHexPopup_ = false;
    }
    if (ImGui::BeginPopupModal(i18n::winTitle("Nuevo mapa hexagonal"), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
      if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
      ImGui::InputText(TR("Nombre"), &hexNew_.name);
      ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8);
      ImGui::InputInt(TR("Columnas"), &hexNew_.cols);
      ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8);
      ImGui::InputInt(TR("Filas"), &hexNew_.rows);
      ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8);
      ImGui::InputFloat(TR("Radio del hexágono (px)"), &hexNew_.size, 1.0f, 5.0f, "%.0f");
      if (ImGui::BeginCombo(TR("Juego de tiles"), TR(hexStyleById(hexNew_.style).label))) {
        for (const HexStyle* s : hexStyles())
          if (ImGui::Selectable(TR(s->label), hexNew_.style == s->id)) hexNew_.style = s->id;
        ImGui::EndCombo();
      }
      hexNew_.cols = std::clamp(hexNew_.cols, 1, 500);
      hexNew_.rows = std::clamp(hexNew_.rows, 1, 500);
      hexNew_.size = std::clamp(hexNew_.size, 6.0f, 200.0f);
      ImGui::TextDisabled(TR("%d × %d = %d hexágonos"), hexNew_.cols, hexNew_.rows, hexNew_.cols * hexNew_.rows);
      const bool ok = !text::trim(hexNew_.name).empty();
      ImGui::BeginDisabled(!ok);
      if (ImGui::Button(TR("Crear"))) {
        const std::string id = project_->createHexMap(hexNew_.name, hexNew_.cols, hexNew_.rows, hexNew_.size, hexNew_.style);
        open(id);
        mapView_.needFit = true;
        mapView_.tool = MapViewState::Tool::Terrain;
        ImGui::CloseCurrentPopup();
      }
      ImGui::EndDisabled();
      ImGui::SameLine();
      if (ImGui::Button(TR("Cancelar")) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
      ImGui::EndPopup();
    }

    // popup: confirmar borrado
    if (openDeletePopup_) {
      ImGui::OpenPopup(i18n::winTitle("Eliminar entidad"));
      openDeletePopup_ = false;
    }
    if (ImGui::BeginPopupModal(i18n::winTitle("Eliminar entidad"), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
      const Entity* e = project_->index().find(pendingDeleteId_);
      if (!e) {
        ImGui::CloseCurrentPopup();
      } else {
        ImGui::Text(TR("¿Eliminar «%s»?"), e->name.c_str());
        const auto& back = project_->index().backlinks(e->id);
        if (!back.empty()) ImGui::TextColored(theme::palette().warn, TR("%zu entidades la enlazan; esos links quedarán rotos."), back.size());
        ImGui::TextDisabled(TR("El archivo va a la papelera (.trash) y se puede deshacer con Ctrl+Z."));
        if (ImGui::Button(TR("Eliminar"))) {
          if (selected_ == pendingDeleteId_) selected_.clear();
          project_->deleteEntity(pendingDeleteId_);
          ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(TR("Cancelar"))) ImGui::CloseCurrentPopup();
      }
      ImGui::EndPopup();
    }

  }
  if (showDiag_) drawDiagnostics();
  if (showNpcGen_ && project_) drawNpcGen();
  if (showDungeonGen_ && project_) drawDungeonGen();
  if (showSettings_) drawSettingsWindow();
  if (showAbout_) drawAboutWindow();
  if (showDemo_) ImGui::ShowDemoWindow(&showDemo_);

  // El foco de una pestaña acoplada solo "pega" cuando la barra de pestañas ya existe (tras restaurar el layout)
  if (!focusRequest_.empty() && frameCounter_ >= 4) {
    ImGui::SetWindowFocus(i18n::winTitle(focusRequest_.c_str()));
    focusRequest_.clear();
  }
  if (!cli_.screenshot.empty() && frameCounter_ >= std::max(cli_.frames, 5)) screenshotRequested_ = true;
}

// ------------------------------------------------------------------------------------------ menús

void Workspace::drawMenuBar() {
  if (!ImGui::BeginMainMenuBar()) return;
  if (ImGui::BeginMenu(TR("Archivo"))) {
    if (ImGui::MenuItem(TR("Nuevo proyecto…"))) requestFolder(DialogPurpose::NewProject, "Carpeta del nuevo proyecto");
    if (ImGui::MenuItem(TR("Abrir proyecto…"))) requestFolder(DialogPurpose::OpenProject, "Abrir proyecto");
    if (ImGui::BeginMenu(TR("Recientes"), !settings_.recent.empty())) {
      for (const auto& r : settings_.recent)
        if (ImGui::MenuItem(r.c_str())) {
          std::string err;
          if (!openProject(paths::fromUtf8(r), err)) setStatus(err, true);
        }
      ImGui::EndMenu();
    }
    ImGui::Separator();
    if (ImGui::MenuItem(TR("Guardar ahora"), settings_.shortcut("save").c_str(), false, project_ != nullptr)) {
      project_->flush(false);
      setStatus(TR("Guardado"));
    }
    if (ImGui::MenuItem(TR("Cerrar proyecto"), nullptr, false, project_ != nullptr)) closeProject();
    ImGui::Separator();
    if (ImGui::BeginMenu(TR("Exportar"), project_ != nullptr)) {
      if (ImGui::MenuItem(TR("Libro en Markdown"))) exportBook(false);
      if (ImGui::MenuItem(TR("Libro en PDF (pandoc + typst)"))) exportBook(true);
      ImGui::EndMenu();
    }
    ImGui::Separator();
    if (ImGui::MenuItem(TR("Salir"), "Alt+F4")) quit_ = true;
    ImGui::EndMenu();
  }
  if (project_ && ImGui::BeginMenu(TR("Editar"))) {
    const auto& h = project_->history();
    const std::string undoLabel = h.canUndo() ? std::string(TR("Deshacer: ")) + h.undoLabel() : std::string(TR("Deshacer"));
    const std::string redoLabel = h.canRedo() ? std::string(TR("Rehacer: ")) + h.redoLabel() : std::string(TR("Rehacer"));
    if (ImGui::MenuItem(undoLabel.c_str(), settings_.shortcut("undo").c_str(), false, h.canUndo())) project_->undo();
    if (ImGui::MenuItem(redoLabel.c_str(), settings_.shortcut("redo").c_str(), false, h.canRedo())) project_->redo();
    ImGui::Separator();
    if (ImGui::MenuItem(TR("Nueva entidad…"), settings_.shortcut("new_entity").c_str())) openCreatePopup_ = true;
    if (ImGui::MenuItem(TR("Buscar…"), settings_.shortcut("palette").c_str())) {
      palette_.open = true;
      palette_.justOpened = true;
      palette_.query.clear();
    }
    ImGui::Separator();
    if (ImGui::MenuItem(TR("Atrás"), settings_.shortcut("back").c_str(), false, histPos_ > 0)) goBack();
    if (ImGui::MenuItem(TR("Adelante"), settings_.shortcut("forward").c_str(), false, histPos_ + 1 < static_cast<int>(history_.size()))) goForward();
    ImGui::EndMenu();
  }
  if (project_ && ImGui::BeginMenu(TR("Mapa"))) {
    if (ImGui::MenuItem(TR("Nuevo mapa desde imagen…"))) requestImage(DialogPurpose::NewMapImage);
    if (ImGui::MenuItem(TR("Nuevo mapa hexagonal…"))) openHexPopup_ = true;
    ImGui::Separator();
    ImGui::MenuItem(TR("Vista de jugadores"), nullptr, &showPlayer_);
    if (ImGui::MenuItem(TR("Enviar vista de jugadores a pantalla completa"))) pushToPlayers(true);
    ImGui::EndMenu();
  }
  if (ImGui::BeginMenu(TR("Ver"))) {
    if (project_) {
      ImGui::MenuItem(TR("Navegador"), nullptr, &showNavigator_);
      ImGui::MenuItem(TR("Ficha"), nullptr, &showSheet_);
      ImGui::MenuItem(TR("Notas"), nullptr, &showNotes_);
      ImGui::MenuItem(TR("Relaciones"), nullptr, &showRelations_);
      ImGui::MenuItem(TR("Mapa"), nullptr, &showMap_);
      ImGui::MenuItem(TR("Party"), nullptr, &showParty_);
      ImGui::MenuItem(TR("Iniciativa"), nullptr, &showInitiative_);
      ImGui::MenuItem(TR("Generador de NPC"), nullptr, &showNpcGen_);
      ImGui::MenuItem(TR("Generador de mazmorras"), nullptr, &showDungeonGen_);
      ImGui::MenuItem(TR("Grafo"), nullptr, &showGraph_);
      ImGui::MenuItem(TR("Vista de jugadores"), nullptr, &showPlayer_);
      ImGui::Separator();
      if (ImGui::MenuItem(TR("Restablecer disposición"))) defaultLayoutPending_ = true;
    }
    if (ImGui::BeginMenu(TR("Tema"))) {
      for (const auto& t : theme::names())
        if (ImGui::MenuItem(TR(t.c_str()), nullptr, settings_.theme == t)) {
          settings_.theme = t;
          applyTheme();
          settings_.save();
        }
      ImGui::EndMenu();
    }
    ImGui::Separator();
    ImGui::MenuItem(TR("Diagnóstico"), nullptr, &showDiag_);
    ImGui::MenuItem(TR("Demo de ImGui"), nullptr, &showDemo_);
    ImGui::EndMenu();
  }
  if (ImGui::BeginMenu(TR("Ayuda"))) {
    if (ImGui::BeginMenu(TR("Idioma"))) {
      if (ImGui::MenuItem(TR("Automático"), nullptr, settings_.language == "auto")) {
        settings_.language = "auto";
        applyLanguage();
      }
      for (const auto lang : {i18n::Lang::Es, i18n::Lang::En})
        if (ImGui::MenuItem(i18n::displayName(lang), nullptr, settings_.language == i18n::code(lang))) {
          settings_.language = i18n::code(lang);
          applyLanguage();
        }
      ImGui::EndMenu();
    }
    ImGui::MenuItem(TR("Configuración…"), nullptr, &showSettings_);
    ImGui::MenuItem(TR("Acerca de…"), nullptr, &showAbout_);
    ImGui::EndMenu();
  }
  // botones de historial (atrás / adelante), siempre visibles
  {
    const bool canBack = histPos_ > 0;
    const bool canFwd = histPos_ + 1 < static_cast<int>(history_.size());
    ImGui::SameLine(0, 18);
    ImGui::BeginDisabled(!canBack);
    if (ImGui::ArrowButton("##navback", ImGuiDir_Left)) goBack();
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
      ImGui::SetTooltip("%s (%s)", TR("Atrás"), settings_.shortcut("back").c_str());
    ImGui::BeginDisabled(!canFwd);
    if (ImGui::ArrowButton("##navfwd", ImGuiDir_Right)) goForward();
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
      ImGui::SetTooltip("%s (%s)", TR("Adelante"), settings_.shortcut("forward").c_str());
  }
  ImGui::EndMainMenuBar();
}

void Workspace::drawStatusBar() {
  ImGuiViewport* vp = ImGui::GetMainViewport();
  const float h = ImGui::GetFrameHeight();
  ImGuiWindowFlags flags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_MenuBar;
  if (ImGui::BeginViewportSideBar("##status", vp, ImGuiDir_Down, h, flags)) {
    if (ImGui::BeginMenuBar()) {
      const bool unsaved = project_->hasUnsavedChanges();
      const ImVec2 p = ImGui::GetCursorScreenPos();
      const float r = ImGui::GetFontSize() * 0.25f;
      ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(p.x + r + 2, p.y + ImGui::GetFrameHeight() * 0.5f), r,
                                                  ImGui::ColorConvertFloat4ToU32(unsaved ? theme::palette().warn : theme::palette().ok));
      ImGui::Dummy(ImVec2(r * 2 + 6, 1));
      ImGui::Text("%s", project_->name().c_str());
      ImGui::TextDisabled(TR("| %zu entidades | %s"), project_->index().size(), unsaved ? TR("guardando…") : TR("guardado"));
      if (!status_.empty() && ImGui::GetTime() < statusUntil_) {
        ImGui::TextDisabled("|");
        ImGui::TextColored(statusError_ ? theme::palette().danger : theme::palette().accent, "%s", status_.c_str());
      }
      if (!project_->conflicts().empty()) {
        ImGui::TextColored(theme::palette().danger, TR("| %zu conflicto(s) con cambios externos (ver Ficha)"), project_->conflicts().size());
      }
      ImGui::EndMenuBar();
    }
    ImGui::End();
  }
}

void Workspace::drawDockHost() {
  ImGuiViewport* vp = ImGui::GetMainViewport();
  ImGui::SetNextWindowPos(vp->WorkPos);
  ImGui::SetNextWindowSize(vp->WorkSize);
  ImGui::SetNextWindowViewport(vp->ID);
  ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
                           ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus |
                           ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings;
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  ImGui::Begin("##dockhost", nullptr, flags);
  ImGui::PopStyleVar(3);
  const ImGuiID dockId = ImGui::GetID("MainDockSpace");
  if (defaultLayoutPending_) {
    defaultLayoutPending_ = false;
    buildDefaultLayout(dockId, vp->WorkSize);
  }
  ImGui::DockSpace(dockId, ImVec2(0, 0), ImGuiDockNodeFlags_None);
  ImGui::End();
}

void Workspace::buildDefaultLayout(unsigned dockId, const ImVec2& size) {
  ImGui::DockBuilderRemoveNode(dockId);
  ImGui::DockBuilderAddNode(dockId, ImGuiDockNodeFlags_DockSpace);
  ImGui::DockBuilderSetNodeSize(dockId, size);
  ImGuiID center = dockId, left = 0, right = 0, bottom = 0;
  left = ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, 0.20f, nullptr, &center);
  right = ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.28f, nullptr, &center);
  bottom = ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.28f, nullptr, &center);
  ImGui::DockBuilderDockWindow("###Navegador", left);
  ImGui::DockBuilderDockWindow("###Ficha", right);
  ImGui::DockBuilderDockWindow("###Relaciones", right);
  ImGui::DockBuilderDockWindow("###Notas", center);
  ImGui::DockBuilderDockWindow("###Mapa", center);
  ImGui::DockBuilderDockWindow("###Grafo", center);
  ImGui::DockBuilderDockWindow("###Party", bottom);
  ImGui::DockBuilderDockWindow("###Iniciativa", bottom);
  ImGui::DockBuilderDockWindow("###Diagnóstico", bottom);
  ImGui::DockBuilderFinish(dockId);
}

// ------------------------------------------------------------------------------------------ bienvenida

void Workspace::drawWelcome() {
  ImGuiViewport* vp = ImGui::GetMainViewport();
  ImGui::SetNextWindowPos(vp->WorkPos);
  ImGui::SetNextWindowSize(vp->WorkSize);
  ImGui::SetNextWindowViewport(vp->ID);
  ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking |
                           ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus;
  if (ImGui::Begin("##welcome", nullptr, flags)) {
    const float fs = ImGui::GetFontSize();
    const float w = std::min(fs * 34, vp->WorkSize.x - 40);
    ImGui::SetCursorPos(ImVec2((vp->WorkSize.x - w) * 0.5f, vp->WorkSize.y * 0.18f));
    ImGui::BeginGroup();
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 2.2f);
    ImGui::TextColored(theme::palette().accent, TR("GM Ledger"));
    ImGui::PopFont();
    ImGui::TextDisabled(TR("Entidades, mapas, historia y party en archivos de texto plano."));
    ImGui::Dummy(ImVec2(0, fs));
    if (ImGui::Button(TR("Nuevo proyecto…"), ImVec2(fs * 12, 0))) requestFolder(DialogPurpose::NewProject, "Nuevo proyecto");
    ImGui::SameLine();
    if (ImGui::Button(TR("Abrir proyecto…"), ImVec2(fs * 12, 0))) requestFolder(DialogPurpose::OpenProject, "Abrir proyecto");
    if (!openError_.empty()) {
      ImGui::Dummy(ImVec2(0, fs * 0.5f));
      ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + w);
      ImGui::TextColored(theme::palette().danger, "%s", openError_.c_str());
      ImGui::PopTextWrapPos();
    }
    if (!settings_.recent.empty()) {
      ImGui::Dummy(ImVec2(0, fs));
      ImGui::TextUnformatted(TR("Recientes"));
      ImGui::Separator();
      for (const auto& r : settings_.recent) {
        if (ImGui::Selectable(r.c_str())) {
          std::string err;
          if (!openProject(paths::fromUtf8(r), err)) openError_ = err;
        }
      }
    }
    ImGui::EndGroup();
  }
  ImGui::End();
}

// ------------------------------------------------------------------------------------------ paleta de búsqueda (Ctrl+K)

void Workspace::drawPalette() {
  if (!palette_.open) return;
  ImGuiViewport* vp = ImGui::GetMainViewport();
  const float fs = ImGui::GetFontSize();
  ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y * 0.15f), ImGuiCond_Always,
                          ImVec2(0.5f, 0.0f));
  ImGui::SetNextWindowSize(ImVec2(fs * 32, 0));
  ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                           ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking;
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10, 10));
  if (ImGui::Begin("##palette", &palette_.open, flags)) {
    if (palette_.justOpened) {
      ImGui::SetKeyboardFocusHere();
      palette_.justOpened = false;
    }
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::InputTextWithHint("##q", TR("Buscar entidades… (flechas para elegir, Enter abre, Esc cierra)"), &palette_.query)) palette_.sel = 0;

    std::vector<std::string> ids;
    if (text::trim(palette_.query).empty()) {
      for (auto it = history_.rbegin(); it != history_.rend() && ids.size() < 10; ++it)
        if (project_->index().find(*it) && std::find(ids.begin(), ids.end(), *it) == ids.end()) ids.push_back(*it);
    } else {
      for (const auto& h : project_->index().search(palette_.query, 12)) ids.push_back(h.id);
    }
    const bool canCreate = !text::trim(palette_.query).empty() &&
                           project_->index().resolve(palette_.query).kind == Resolution::Kind::None;
    const int total = static_cast<int>(ids.size()) + (canCreate ? 1 : 0);
    if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) palette_.sel = std::min(palette_.sel + 1, std::max(0, total - 1));
    if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) palette_.sel = std::max(0, palette_.sel - 1);
    int chosen = -1;
    if (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter)) chosen = palette_.sel;
    if (ImGui::IsKeyPressed(ImGuiKey_Escape)) palette_.open = false;

    ImGui::Separator();
    if (text::trim(palette_.query).empty() && !ids.empty()) ImGui::TextDisabled(TR("Recientes"));
    for (int i = 0; i < static_cast<int>(ids.size()); ++i) {
      const Entity* e = project_->index().find(ids[static_cast<std::size_t>(i)]);
      if (!e) continue;
      ImGui::PushID(i);
      if (ImGui::Selectable("##r", i == palette_.sel, ImGuiSelectableFlags_AllowOverlap)) chosen = i;
      ImGui::SameLine();
      ImGui::PushStyleColor(ImGuiCol_Text, theme::typeColor(e->type));
      ImGui::Text("%s", typeLabel(e->type).c_str());
      ImGui::PopStyleColor();
      ImGui::SameLine(fs * 9);
      ImGui::TextUnformatted(e->name.c_str());
      if (!e->summary.empty()) {
        ImGui::SameLine();
        ImGui::TextDisabled("— %s", e->summary.substr(0, 60).c_str());
      }
      ImGui::PopID();
    }
    if (canCreate) {
      const int i = static_cast<int>(ids.size());
      if (ImGui::Selectable((TR("Crear «") + palette_.query + "»…").c_str(), palette_.sel == i)) chosen = i;
    }
    if (chosen >= 0) {
      palette_.open = false;
      if (chosen < static_cast<int>(ids.size())) open(ids[static_cast<std::size_t>(chosen)]);
      else if (canCreate) createEntityPrompt(palette_.query);
    }
    // un clic fuera de la paleta la cierra
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows)) palette_.open = false;
  }
  ImGui::End();
  ImGui::PopStyleVar();
}

// ------------------------------------------------------------------------------------------ diagnóstico y ajustes

void Workspace::drawDiagnostics() {
  ImGuiIO& io = ImGui::GetIO();
  if (ImGui::Begin(i18n::winTitle("Diagnóstico"), &showDiag_)) {
    ImGui::Text(TR("FPS: %.1f"), io.Framerate);
    ImGui::Text(TR("Escala DPI: %.2f  |  Escala UI: %.2f"), ImGui::GetStyle().FontScaleDpi, settings_.uiScale);
    ImGui::Text(TR("Framebuffer: %.0fx%.0f"), io.DisplaySize.x * io.DisplayFramebufferScale.x, io.DisplaySize.y * io.DisplayFramebufferScale.y);
    ImGui::Text(TR("Datos de usuario: %s"), paths::toUtf8(paths::userDataDir()).c_str());
    if (project_) {
      ImGui::Separator();
      ImGui::Text(TR("Proyecto: %s"), paths::toUtf8(project_->root()).c_str());
      ImGui::Text(TR("Entidades: %zu"), project_->index().size());
      ImGui::Text(TR("Historial: %s / %s"), project_->history().canUndo() ? project_->history().undoLabel().c_str() : "-",
                  project_->history().canRedo() ? project_->history().redoLabel().c_str() : "-");
      if (!project_->warnings().empty()) {
        ImGui::Separator();
        ImGui::TextColored(theme::palette().warn, TR("Avisos al abrir:"));
        for (const auto& w : project_->warnings()) ImGui::BulletText("%s", w.c_str());
      }
    }
    ImGui::Separator();
    static std::string test = "Acentos: áéíóú ñ ü ¿Qué tal? ¡Hola! — «comillas» … ·";
    ImGui::TextUnformatted(TR("Prueba de texto:"));
    ImGui::InputText("##t", &test);
  }
  ImGui::End();
}

namespace {

// Créditos de los componentes de terceros (se muestran en Ayuda → Acerca de…).
struct Credit {
  const char* what;
  const char* who;
  const char* license;
  const char* url;
};
constexpr Credit kCredits[] = {
    {"Tiles hexagonales", "C. Martins", "CC BY", "https://creativecommons.org/licenses/by/4.0/"},
    {"Dear ImGui", "Omar Cornut y colaboradores", "MIT", "https://github.com/ocornut/imgui"},
    {"SDL3", "Sam Lantinga y colaboradores", "zlib", "https://libsdl.org"},
    {"FreeType", "The FreeType Project", "FreeType License / MIT", "https://freetype.org"},
    {"nlohmann/json", "Niels Lohmann", "MIT", "https://github.com/nlohmann/json"},
    {"stb", "Sean Barrett", "Dominio público / MIT", "https://github.com/nothings/stb"},
    {"Roboto (fuente)", "Google", "Apache 2.0", "https://github.com/googlefonts/roboto"},
};

}  // namespace

void Workspace::drawAboutWindow() {
  ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 34, ImGui::GetFontSize() * 26), ImGuiCond_Appearing);
  if (ImGui::Begin(i18n::winTitle("Acerca de"), &showAbout_)) {
    ImGui::Text("GM Ledger %s", CM_VERSION);
    ImGui::TextWrapped("%s", TR("Herramienta liviana para gestionar campañas de rol: todo se guarda en texto plano."));
    ImGui::SeparatorText(TR("Créditos"));
    ImGui::TextWrapped("%s", TR("Las ilustraciones y componentes de terceros que usa la aplicación:"));
    ImGui::Spacing();
    for (const Credit& c : kCredits) {
      ImGui::BulletText("%s", TR(c.what));
      ImGui::Indent();
      ImGui::TextDisabled("%s — %s", TR(c.who), TR(c.license));
      ImGui::TextDisabled("%s", c.url);
      ImGui::Unindent();
    }
  }
  ImGui::End();
}

void Workspace::drawSettingsWindow() {
  ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 36, ImGui::GetFontSize() * 28), ImGuiCond_Appearing);
  if (ImGui::Begin(i18n::winTitle("Configuración"), &showSettings_)) {
    // idioma: "Automático" sigue al sistema
    {
      const std::string current = settings_.language == "auto" ? std::string(TR("Automático")) + " (" + i18n::displayName(i18n::language()) + ")"
                                                              : i18n::displayName(i18n::fromCode(settings_.language, i18n::Lang::Es));
      if (ImGui::BeginCombo(TR("Idioma"), current.c_str())) {
        if (ImGui::Selectable(TR("Automático"), settings_.language == "auto")) {
          settings_.language = "auto";
          applyLanguage();
        }
        for (const auto lang : {i18n::Lang::Es, i18n::Lang::En})
          if (ImGui::Selectable(i18n::displayName(lang), settings_.language == i18n::code(lang))) {
            settings_.language = i18n::code(lang);
            applyLanguage();
          }
        ImGui::EndCombo();
      }
    }
    if (ImGui::BeginCombo(TR("Tema"), TR(settings_.theme.c_str()))) {
      for (const auto& t : theme::names())
        if (ImGui::Selectable(TR(t.c_str()), settings_.theme == t)) {
          settings_.theme = t;
          applyTheme();
        }
      ImGui::EndCombo();
    }
    if (ImGui::SliderFloat(TR("Escala de la interfaz"), &settings_.uiScale, 0.75f, 2.0f, "%.2f")) applyTheme();
    ImGui::InputText(TR("Plantilla typst (PDF)"), &settings_.pdfTemplate);
    ImGui::TextDisabled(TR("Si queda vacía se busca Pdf/plantilla.typ junto al proyecto."));
    ImGui::Separator();
    ImGui::TextUnformatted(TR("Atajos de teclado (ej.: Ctrl+Shift+K, Ctrl+Left, F)"));
    static const std::vector<std::pair<const char*, const char*>> actions = {
        {"save", "Guardar"},   {"undo", "Deshacer"},          {"redo", "Rehacer"},
        {"palette", "Buscar"}, {"new_entity", "Nueva entidad"}, {"back", "Atrás"},
        {"forward", "Adelante"}, {"toggle_preview", "Alternar vista de notas"}, {"fit_map", "Ajustar mapa"},
    };
    if (ImGui::BeginTable("##keys", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
      for (const auto& [id, label] : actions) {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::TextUnformatted(TR(label));
        ImGui::TableSetColumnIndex(1);
        std::string v = settings_.shortcut(id);
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::InputText((std::string("##") + id).c_str(), &v)) settings_.shortcuts[id] = v;
      }
      ImGui::EndTable();
    }
    if (ImGui::Button(TR("Restablecer atajos"))) settings_.shortcuts.clear();
    ImGui::SameLine();
    if (ImGui::Button(TR("Guardar"))) {
      settings_.save();
      setStatus(TR("Configuración guardada"));
    }
  }
  ImGui::End();
}

}  // namespace dw
