# GM Ledger

Herramienta de escritorio **liviana** para gestionar campañas de rol (C++20 · SDL3 · OpenGL 3.3 · Dear ImGui).
Todo se guarda en **texto plano** (Markdown + YAML + JSON). Diseño y estado: [Architecture.md](../Architecture.md).

## Qué hace
- **Entidades** (NPC, lugar, facción, ítem, sesión, nota, mapa, PJ, monstruo, lore) como archivos `.md` con frontmatter.
- **Links** `[[Nombre]]`, relaciones tipadas, backlinks, búsqueda (Ctrl+K) y **grafo** de relaciones.
- **Notas** con un **editor WYSIWYG**: se escribe sobre el texto ya formateado, sin ver `**` ni `#`. Cursor donde hacés clic, selección con teclado y ratón, negrita/cursiva reales (Ctrl+B / Ctrl+I), atajos tipo Markdown (`# `, `- `, `> `, `1. `), menú `/` para insertar bloques, `[[` con autocompletado, tablas por celdas, pegado de varios renglones y reordenar bloques desde su asa. También hay modos Markdown, dividido y lectura. Renombrar una entidad reescribe los enlaces. El archivo sigue siendo Markdown puro y no se reescribe si no lo tocás.
- **Español e inglés**: *Ayuda → Idioma* (Automático, Español, English); cambia en caliente y se recuerda.
- **Mapas**: grilla, pins vinculados a entidades, fichas, dibujo, regla con escala, **niebla de guerra** y **vista de jugadores** en otra ventana/monitor.
- **Mapas hexagonales** para diseñar el mundo: pincel y relleno con tiles (biomas, elementos, rotación), dos juegos de tiles, pins vinculados a las fichas y exportación a PNG, hover con el terreno de cada hexágono y overlay de zonas de influencia.
- **Ayuda → Acerca de…**: créditos de los componentes de terceros.
- **Party**: PV, condiciones, **iniciativa** y encuentros guardados.
- Exportación a libro Markdown/PDF.
- Deshacer/rehacer en todo, guardado automático, backups rotativos, detección de cambios externos.

## Compilar

Las dependencias (SDL3, ImGui, FreeType, nlohmann/json, stb, doctest) se descargan solas con CMake FetchContent
la primera vez (hace falta conexión a internet y git).

### Windows (Visual Studio 2026 / 2022)
```
cmake --preset windows
cmake --build --preset windows-release      # o windows-debug
build\windows\bin\gml.exe
```
> Con Visual Studio 2022 cambiar el generador en `CMakePresets.json` a `Visual Studio 17 2022`.

### Linux
Compilador con C++20 y `std::format`: **GCC ≥ 13** o **Clang ≥ 17** (Ubuntu 24.04 sirve tal cual).

```
sudo apt install build-essential cmake ninja-build git pkg-config \
  libgl1-mesa-dev libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxfixes-dev \
  libxss-dev libxkbcommon-dev libwayland-dev wayland-protocols libdecor-0-dev \
  libasound2-dev libpulse-dev libudev-dev libdrm-dev libgbm-dev libegl1-mesa-dev libxtst-dev
cmake --preset linux
cmake --build --preset linux-release
./build/linux/bin/Release/gml
```
Fedora: `sudo dnf install gcc-c++ cmake ninja-build git mesa-libGL-devel libX11-devel libXext-devel libXrandr-devel libXcursor-devel libXi-devel libXfixes-devel libxkbcommon-devel wayland-devel libdecor-devel alsa-lib-devel pulseaudio-libs-devel systemd-devel libdrm-devel mesa-libgbm-devel`

### Paquete
```
cpack --config build/windows/CPackConfig.cmake -C Release   # ZIP portable
```

## Pruebas

| Capa | Qué cubre | Cómo correrla |
|---|---|---|
| **Unitarias** (doctest, label `unit`) | parser YAML y frontmatter, índice, comandos, proyecto, mapas, encuentros, importador, exportador, modelo de documento del editor y **tests de propiedades** con datos aleatorios (semilla fija): roundtrip exacto de 4000 Markdown, 400 secuencias de operaciones sobre el documento, YAML y entidades ida y vuelta, backlinks incrementales vs. recálculo completo | `.\scripts\test.ps1` (Windows) · `./scripts/test-linux.sh` (Linux) |
| **Localización** (dentro de `unit`) | un test **escanea el código fuente** y falla si algún `TR("…")` no tiene traducción al inglés; integridad de la tabla (claves únicas, mismos `%d/%s`), `tr`, `winTitle`, `##id` y `@@contexto` | incluido en `.\scripts\test.ps1` |
| **Interfaz** (label `ui`) | 21 escenarios del editor WYSIWYG, el menú `/` y tablas con entrada simulada (`tests/ui/*.script`; los `*_en.script` corren con la interfaz en inglés): se ejecuta la app sobre una copia de `tests/fixtures/mini` y se compara el archivo resultante con `*.expected.md` | `.\scripts\test.ps1 -Ui` · `./scripts/test-linux.sh --ui` (usa `xvfb-run` si no hay escritorio) |
| **Linux desde Windows** | las anteriores dentro de Ubuntu 24.04 + GCC 13 (Docker) | `.\scripts\test-linux-docker.ps1 [-Ui]` |

Para agregar un escenario de interfaz: crear `tests/ui/<nombre>.script` (órdenes de `--script`; con `ui select <entidad>`, `ui rich.activate N`, `ui rich.format …` no dependen de coordenadas de píxeles), correrlo una vez, revisar el resultado y guardarlo como `<nombre>.expected.md`. Cada ejecución usa `--user-data` aislado: no toca tus ajustes.

### Agregar o cambiar un texto de la interfaz
Se escribe en el código como `TR("Texto en español")` (la clave es el español) y se agrega la traducción en `scripts/i18n/strings_en.py`; luego `python scripts/i18n/update.py` regenera `src/i18n/Strings.cpp` y avisa de lo que falte (`--check` solo verifica). Para el mismo texto con significados distintos se usa un contexto: `TR("Ficha@@token")`. Los títulos de ventana usan `i18n::winTitle("Texto")` para que su identificador no cambie con el idioma.

Los tests unitarios dependen de la plataforma solo en lo que prueban (rutas, archivos, hilos); los de interfaz necesitan OpenGL 3.3 (en Linux sin GPU, Mesa llvmpipe con xvfb).

## Primeros pasos
1. Abrí la app → **Nuevo proyecto con el mundo de DarkWorld…** (elegí una carpeta vacía) o **Nuevo proyecto…** para empezar de cero.
2. `Ctrl+K` busca y abre cualquier entidad; arrastrá entidades del Navegador a un mapa.
3. Mapa → **Nuevo mapa desde imagen…** (o arrastrá una imagen sobre la ventana).
4. Mapa → **Vista de jugadores**: llevala al otro monitor o usá *Pantalla completa*.

## Atajos (configurables en Ayuda → Configuración)
| Acción | Atajo |
|---|---|
| Buscar | Ctrl+K |
| Guardar ahora · Deshacer · Rehacer | Ctrl+S · Ctrl+Z · Ctrl+Y |
| Nueva entidad | Ctrl+N |
| Atrás / Adelante | Alt+← / Alt+→ |
| Alternar editar/dividido/vista | Ctrl+E |
| Mapa: mover / mano / lápiz / borrar / pin / ficha / regla / revelar / ocultar | V · H · P · E · I · T · M · R · O |
| Mapa: ajustar a la ventana | F |

## Línea de comandos
```
gml --project <carpeta>
                [--select <entidad>] [--map <mapa>] [--show graph,party,player,palette,settings,diag]
                [--theme oscuro|claro|pergamino] [--notes edit|preview|split]
                [--export md|pdf] [--screenshot <png> --frames N --exit] [--reset-layout]
                [--script <archivo>] [--user-data <carpeta>] [--lang es|en]
```
`--script` es para pruebas: inyecta entrada simulada (una orden por línea): `wait N`, `click x y`, `move x y`, `type texto`, `key enter|backspace|tab|escape|up|down|ctrl+b|…`, `shot archivo.png`, `exit`.
Datos de usuario: `%APPDATA%/GMLedger/gml/` (Windows) · `~/.local/share/GMLedger/gml/` (Linux).

## Convenciones
- Código común sin APIs de Windows: `std::filesystem` para rutas, UTF-8 en todo texto.
- Archivos de datos con `\n`, UTF-8 sin BOM y orden de claves estable (diffs limpios).
- Exportar a PDF requiere [pandoc](https://pandoc.org) y [typst](https://typst.app) en el PATH.
