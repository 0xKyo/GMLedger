#pragma once
#include <format>
#include <string_view>
#include <utility>

namespace dw::logger {

enum class Level { Info, Warn, Error };

// Escribe a stderr (y a debug output en Windows). Thread-safe.
void write(Level level, std::string_view message);
// Además de stderr, anexa el log a este archivo (se recorta al abrirlo si pasa de ~1 MB). Útil cuando no hay consola.
void setLogFile(const char* utf8Path);

// Diagnóstico de cuelgues: `trace` anota por dónde va el hilo principal (literal o texto corto) y `heartbeat` marca el fin de cada
// frame. Si pasan más de 1,5 s sin heartbeat, el perro guardián escribe al log la última traza y (en Windows) la pila del hilo principal.
void trace(const char* where);
void traceDetail(std::string_view detail);  // texto libre asociado a la última traza (p. ej. el destino de un enlace)
void heartbeat();
void startWatchdog();  // llamar desde el hilo principal

template <class... Args>
void info(std::format_string<Args...> fmt, Args&&... args) {
  write(Level::Info, std::format(fmt, std::forward<Args>(args)...));
}
template <class... Args>
void warn(std::format_string<Args...> fmt, Args&&... args) {
  write(Level::Warn, std::format(fmt, std::forward<Args>(args)...));
}
template <class... Args>
void error(std::format_string<Args...> fmt, Args&&... args) {
  write(Level::Error, std::format(fmt, std::forward<Args>(args)...));
}

}  // namespace dw::logger
