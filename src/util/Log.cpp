#include "util/Log.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <mutex>
#include <string>
#include <thread>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <dbghelp.h>
#endif

namespace dw::logger {

namespace {
std::mutex g_writeMutex;
std::FILE* g_file = nullptr;
}  // namespace

void setLogFile(const char* utf8Path) {
  std::lock_guard lock(g_writeMutex);
  if (g_file) {
    std::fclose(g_file);
    g_file = nullptr;
  }
  if (!utf8Path || !*utf8Path) return;
#ifdef _WIN32
  const int n = MultiByteToWideChar(CP_UTF8, 0, utf8Path, -1, nullptr, 0);
  std::wstring w(static_cast<std::size_t>(n > 0 ? n : 1), static_cast<wchar_t>(0));
  MultiByteToWideChar(CP_UTF8, 0, utf8Path, -1, w.data(), n);
  std::FILE* probe = _wfopen(w.c_str(), L"rb");
  bool big = false;
  if (probe) {
    std::fseek(probe, 0, SEEK_END);
    big = std::ftell(probe) > (1 << 20);
    std::fclose(probe);
  }
  g_file = _wfopen(w.c_str(), big ? L"wb" : L"ab");
#else
  std::FILE* probe = std::fopen(utf8Path, "rb");
  bool big = false;
  if (probe) {
    std::fseek(probe, 0, SEEK_END);
    big = std::ftell(probe) > (1 << 20);
    std::fclose(probe);
  }
  g_file = std::fopen(utf8Path, big ? "wb" : "ab");
#endif
}

void write(Level level, std::string_view message) {
  std::mutex& mutex = g_writeMutex;
  const char* tag = level == Level::Info ? "INFO " : level == Level::Warn ? "WARN " : "ERROR";

  const auto now = std::chrono::system_clock::now();
  const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000;
  const std::time_t t = std::chrono::system_clock::to_time_t(now);
  std::tm tm{};
#ifdef _WIN32
  localtime_s(&tm, &t);
#else
  localtime_r(&t, &tm);
#endif

  char stamp[32];
  std::snprintf(stamp, sizeof stamp, "%02d:%02d:%02d.%03d", tm.tm_hour, tm.tm_min, tm.tm_sec,
                static_cast<int>(ms));

  std::string line = std::format("[{}] {} {}\n", stamp, tag, message);

  std::lock_guard lock(mutex);
  std::fwrite(line.data(), 1, line.size(), stderr);
  if (g_file) {
    std::fwrite(line.data(), 1, line.size(), g_file);
    std::fflush(g_file);
  }
#ifdef _WIN32
  OutputDebugStringA(line.c_str());
#endif
}

// ------------------------------------------------------------------------------------------ diagnóstico de cuelgues

namespace {
std::atomic<const char*> g_where{"(inicio)"};
std::atomic<long long> g_beat{0};  // ms (steady_clock) del último heartbeat
std::mutex g_detailMutex;
std::string g_detail;

long long nowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

#ifdef _WIN32
// Pila del hilo principal (se suspende un instante). Con el .pdb al lado muestra nombres de función y línea.
void dumpMainThreadStack(HANDLE thread) {
  HANDLE proc = GetCurrentProcess();
  static bool symInit = false;
  if (!symInit) {
    SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
    SymInitialize(proc, nullptr, TRUE);
    symInit = true;
  }
  if (SuspendThread(thread) == static_cast<DWORD>(-1)) return;
  CONTEXT ctx{};
  ctx.ContextFlags = CONTEXT_FULL;
  std::string out;
  if (GetThreadContext(thread, &ctx)) {
    STACKFRAME64 f{};
    f.AddrPC.Offset = ctx.Rip;
    f.AddrFrame.Offset = ctx.Rbp;
    f.AddrStack.Offset = ctx.Rsp;
    f.AddrPC.Mode = f.AddrFrame.Mode = f.AddrStack.Mode = AddrModeFlat;
    for (int i = 0; i < 40; ++i) {
      if (!StackWalk64(IMAGE_FILE_MACHINE_AMD64, proc, thread, &f, &ctx, nullptr, SymFunctionTableAccess64, SymGetModuleBase64, nullptr)) break;
      if (f.AddrPC.Offset == 0) break;
      alignas(SYMBOL_INFO) char buf[sizeof(SYMBOL_INFO) + 256];
      auto* sym = reinterpret_cast<SYMBOL_INFO*>(buf);
      sym->SizeOfStruct = sizeof(SYMBOL_INFO);
      sym->MaxNameLen = 255;
      DWORD64 disp = 0;
      std::string name = "?";
      if (SymFromAddr(proc, f.AddrPC.Offset, &disp, sym)) name = sym->Name;
      IMAGEHLP_LINE64 line{};
      line.SizeOfStruct = sizeof(line);
      DWORD ldisp = 0;
      std::string where;
      if (SymGetLineFromAddr64(proc, f.AddrPC.Offset, &ldisp, &line)) where = std::format("  ({}:{})", line.FileName, line.LineNumber);
      out += std::format("    #{} {}{}\n", i, name, where);
    }
  }
  ResumeThread(thread);
  if (!out.empty()) write(Level::Error, "Pila del hilo principal:\n" + out);
}
#endif
}  // namespace

void trace(const char* where) { g_where.store(where, std::memory_order_relaxed); }

void traceDetail(std::string_view detail) {
  std::lock_guard lock(g_detailMutex);
  g_detail.assign(detail);
}

void heartbeat() { g_beat.store(nowMs(), std::memory_order_relaxed); }

void startWatchdog() {
  static bool started = false;
  if (started) return;
  started = true;
  heartbeat();
#ifdef _WIN32
  HANDLE mainThread = nullptr;
  DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &mainThread, 0, FALSE, DUPLICATE_SAME_ACCESS);
#endif
  std::thread([
#ifdef _WIN32
                  mainThread
#endif
  ] {
    long long lastReport = 0;
    for (;;) {
      std::this_thread::sleep_for(std::chrono::milliseconds(500));
      const long long now = nowMs();
      const long long stalled = now - g_beat.load(std::memory_order_relaxed);
      if (stalled < 1500) {
        lastReport = 0;
        continue;
      }
      if (lastReport != 0 && now - lastReport < 4000) continue;  // no inundar el log
      lastReport = now;
      std::string detail;
      {
        std::lock_guard lock(g_detailMutex);
        detail = g_detail;
      }
      write(Level::Error, std::format("CUELGUE: el frame lleva {:.1f} s sin terminar. Última traza: {}{}", static_cast<double>(stalled) / 1000.0,
                                     g_where.load(std::memory_order_relaxed), detail.empty() ? "" : " | " + detail));
#ifdef _WIN32
      if (mainThread) dumpMainThreadStack(mainThread);
#endif
    }
  }).detach();
}

}  // namespace dw::logger
