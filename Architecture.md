# Architecture — GM Ledger (C++ / SDL3 / OpenGL / Dear ImGui)

Herramienta de escritorio **liviana** para gestionar campañas de rol: entidades (NPCs, lugares, facciones, ítems, sesiones, lore), historia, mapas, links entre entidades y party management. Código en la raíz del proyecto ([`src/`](src/)); el contenido del mundo vive en [`Data/`](Data/).

> Documento vivo. Se actualiza con cada decisión estructural. Registro de cambios al final.
> Estado: **fases 0–10 implementadas** (ver §10 y los pendientes de verificación manual en §12).

---

## 1. Objetivos y no-objetivos

**Objetivos**
- Liviana: un solo ejecutable (~7 MB, SDL3 enlazado estáticamente, fuente embebida), arranque inmediato, sin servidor ni cuenta.
- **Todos los datos de campaña en texto plano**: Markdown + frontmatter YAML y JSON. Legibles, editables a mano, versionables con git, fáciles de exportar. Sin base de datos.
- Proyecto = carpeta portable.
- Entidades enlazadas (`[[links]]`, relaciones tipadas, backlinks, grafo).
- Mapas con imágenes, dibujo, pins, fichas, grilla, regla, niebla de guerra y vista de jugadores.
- Party management: fichas de PJ, HP, condiciones, iniciativa y encuentros.
- **Windows y Linux** como targets obligatorios (macOS best-effort).

**No-objetivos (por ahora)**: multiusuario/red, editor WYSIWYG, mapas 3D, móviles.

---

## 2. Stack (lo que realmente se usa)

| Necesidad | Elección | Notas |
|---|---|---|
| Lenguaje | C++20 | MSVC 19 (VS 2026), GCC ≥ 13, Clang ≥ 17 (`std::format`) |
| Ventana / input / diálogos / procesos | **SDL3 3.4.20** (estática) | `SDL_ShowOpenFolderDialog/FileDialog`, `SDL_CreateProcess` (PDF) |
| Render | **OpenGL 3.3 core** | Sin loader GL propio: solo funciones 1.1 + `glGenerateMipmap` vía `SDL_GL_GetProcAddress`. La niebla es una textura RGBA superpuesta (sin shaders) |
| UI | **Dear ImGui v1.92.9b-docking** | Docking + multi-viewport; `imgui_stdlib` para `std::string` |
| Fuente | **Roboto** (Medium del repo de ImGui + Bold, Medium Italic y Bold Italic de [googlefonts/roboto](https://github.com/googlefonts/roboto) v2.138) y **Cousine** (monoespaciada), embebidas en el ejecutable por `cmake/EmbedFile.cmake` (Apache 2.0, ver `res/fonts/README.md`) | + FreeType 2.14.3 para el rasterizado. Bold/italic reales; `fonts::faceScale()` iguala su tamaño aparente con el cuerpo |
| Localización | **Propia** (`i18n/`): `TR("español")` → tabla es→en | Cambio en caliente; ver Fase 12 |
| Persistencia | Archivos de texto plano | Sin SQLite |
| YAML (frontmatter) | **Subconjunto propio** (`store/Yaml.*`) → `nlohmann::ordered_json` | Determinista, preserva claves desconocidas, errores con n.º de línea |
| JSON | nlohmann/json 3.12.0 | Mapas, encuentros, ajustes |
| Índice / búsqueda | Propio, en memoria, **incremental** | Sin caché en disco (ver §6.6) |
| Watcher | **Sondeo de mtimes** (1,5 s) en el hilo de I/O | Portable; sin APIs de SO |
| Imágenes | stb_image / stb_image_write (commit fijo); reducción propia por promedio de área | `stb_image_resize2` quedó fuera: en el commit fijado está en `deprecated/` |
| Grafo | **Propio** (Fruchterman–Reingold + `ImDrawList`) | Se descartó imnodes/ImNodeFlow |
| Markdown (lectura) | **Propio** (`ui/MarkdownView.*`) | Títulos, listas, tablas, citas, código, imágenes, enlaces y `[[wikilinks]]` |
| Editor WYSIWYG | **Propio** (`doc/Document`, `doc/Inline`, `ui/RichEdit`) | Ver §9.1 |
| Tests | doctest 2.4.12 + CTest + escenarios de UI propios (`--script`) | 68 casos unitarios (~57 000 aserciones, con fuzzing determinista) + 21 escenarios de interfaz. Ver §6.7 |
| Build | **CMake ≥ 3.25 + FetchContent** (tags/commits fijos) + `CMakePresets.json` | Presets `windows` (VS 2026) y `linux` (Ninja Multi-Config) |
| Empaquetado | CPack (ZIP portable) | `cpack -C Release` |
| Exportar PDF | pandoc + typst (externos, opcionales) | Reutiliza `Pdf/plantilla.typ` si existe |

---

## 3. Estructura de carpetas

```
GM Ledger/
├─ Architecture.md            ← este documento
├─ CMakeLists.txt · CMakePresets.json · README.md
├─ cmake/                  ← Dependencies.cmake (FetchContent), EmbedFile.cmake
├─ res/app.manifest        ← Windows: UTF-8 + DPI PerMonitorV2
├─ src/
│  ├─ main.cpp
│  ├─ app/        App (ventana, GL, ImGui, CLI, capturas), Settings
│  ├─ core/       Entity, FieldDefs, Command(s), Project, Json
│  ├─ doc/        Document (bloques de Markdown) · Inline (texto con formato por carácter)
│  ├─ i18n/       I18n (TR, idioma) · Strings.cpp (tabla es→en, generada)
│  ├─ store/      Yaml, EntityFile (frontmatter), Store (I/O, watcher, backups)
│  ├─ index/      Index (nombres, links, backlinks, búsqueda)
│  ├─ map/        MapDoc (+ FogMask) · HexMap (capa hexagonal: celdas bioma+elemento, geometría, relleno, exportación)
│  ├─ party/      Encounter
│  ├─ tools/      Markdown (utilidades), Exporter
│  ├─ ui/         Workspace* (paneles), ImageCache, HexTiles (atlas de tiles), MarkdownView, Theme
│  └─ util/       Log, Paths (UTF-8), Text (acentos, slugs)
├─ scripts/       i18n/ (update.py) · worldmap/generar_mundo.py (borrador del mapa del mundo en hexágonos)
├─ tests/         doctest
└─ data/                     ← datos de la campaña
   ├─ Tiles/                 ← tiles hexagonales (PNG 238×207): en dos capas — `terrain/<bioma>.png` (6 fondos opacos) y `features/<elemento>.png` (27 dibujos con transparencia), compuestos al cargar (`HexStyle::layerPatterns`, `HexTiles.cpp`); agregar un elemento o un bioma = un PNG, sin multiplicar por los demás — y un segundo juego (martins: `terrain/<familia>.png` + `features/<familia>_NN_*.png`, punta arriba); todos de C. Martins (CC BY, acreditado en Ayuda → Acerca de)
   ├─ world/                 ← PROYECTO de GM Ledger (se abre con la app): campaign.yaml + una entidad = un .md
   │  └─ npcs/ locations/ factions/ monsters/ items/ adventures/ lore/ notes/ · assets/ (retratos)
   ├─ source/                ← documentos por tipo (World, Sovereigns, Cities, Characters, Factions, Enemies,
   │                           Dungeons, CampaignOutline, Language, Sessions-Act1..4, Prompts) + images/;
   │                           fuente del importador. Llevan frontmatter YAML (title, kind, related; las sesiones, act/levels/sessions)
   └─ DecisionLog.md         ← registro de decisiones (fuera del proyecto)
```

`GMLCore` (todo menos `app/` y `ui/`) no depende de ImGui: se testea sin ventana.

---

## 4. Formato de proyecto en disco

```
MiCampaña/
├─ campaign.yaml              ← name, format, types (campos personalizados), link_kinds
├─ npcs/ locations/ factions/ items/ sessions/ notes/ lore/ monsters/ party/ maps/
│  ├─ durgak.md               ← una entidad = un archivo
│  ├─ tierra-baja.md          ← entidad `map`
│  ├─ tierra-baja.map.json    ← grilla, escala, pins, fichas, trazos, niebla (texto)
│  └─ party/encounters/*.json ← estado de combates
├─ assets/                    ← imágenes originales
├─ export/                    ← libro exportado (.md/.typ/.pdf)
├─ .cache/thumbs/             ← miniaturas (descartable)
├─ .backups/<fecha-hora>/     ← copias rotativas (10)
└─ .trash/                    ← entidades eliminadas
```

### 4.1 Entidad

```markdown
---
id: durgak-4f2a
type: npc
name: Durgak
aliases: [El Herrero]
summary: Herrero enano exiliado
tags: [enano, herrero]
portrait: assets/durgak.png
links:
  member_of: [Gremio de Herreros]
  enemy: [Mahirum]
fields:
  race: Enano
custom_key: se preserva aunque la app no la conozca
---

# Durgak

Huyó de [[Karak-Zul]]. Odia a [[Mahirum|el Contador]].
```

- `id` estable (sobrevive a renombres); un archivo a mano sin `id` recibe uno al abrirse.
- Archivos `.md` **sin frontmatter** se ignoran (no son entidades).
- Escritura determinista y atómica (tmp + rename), `\n`, UTF-8 sin BOM → diffs limpios en git.

### 4.2 Mapa (`*.map.json`)

Coordenadas en píxeles de la imagen original. Contiene `grid` (none/square/hex), `scale`, `pins` (icono, etiqueta, entidad enlazada, oculto), `tokens` (tamaño en casillas, entidad enlazada), `strokes` (dibujo vectorial) y `fog`.

**La niebla se guarda como lista de operaciones** (`reveal`/`hide` × `circle`/`rect`/`all`), no como PNG: es texto plano, deshacible y se rasteriza en memoria a ≤1024 px. (Decisión que reemplaza a `*.fog.png` del diseño inicial.)

### 4.3 Encuentro (`party/encounters/*.json`)
Ronda, turno activo y combatientes (iniciativa, PV, CA, condiciones, entidad enlazada).

### 4.4 Ajustes de usuario (no son datos de campaña)
`<datos de usuario>/settings.json` (tema, escala, atajos, recientes) y `layout.ini` (disposición de paneles).

---

## 5. Modelo en memoria

```
Entity { id, type, name, summary, portrait, body, aliases, tags, links[kind,target], fields, extra, path }
Index
  entidades por id / por ruta
  nombre y alias normalizados (sin acentos, minúsculas) → ids   (resuelve [[Nombre]], alias o id)
  postings: palabra → ids        (búsqueda AND con prefijo)
  backlinks incrementales        (se recalculan solo las entidades editadas; completo si cambian nombres)
  listas por tipo ordenadas (cacheadas)  ·  revision()  (para cachear derivados, p. ej. el grafo)
```

- Menciones (`[[x]]`, `[[x|alias]]`, `[[x#sección]]`) se derivan del cuerpo; ignoran bloques de código.
- Links tipados viven en el frontmatter. Resolución: única / ambigua / rota.
- Tipos y campos: `FieldDefs` (por defecto) sobrescribibles desde `campaign.yaml`.

---

## 6. Arquitectura de la aplicación

```
UI (Workspace*) ─▶ Project ─▶ Command stack (undo/redo)
                     │  └──▶ Index (memoria)
                     ▼
                   Store ── hilo de I/O: escrituras atómicas, papelera, backups, watcher
ImageCache ── hilo de decodificación + subida a GPU en el hilo principal
```

### 6.1 Undo/redo
Todas las mutaciones son `Command`: `EditEntitiesCmd` (una o varias entidades, p. ej. renombrar con cascada), `CreateEntityCmd`, `DeleteEntityCmd`, `MapEditCmd`. Las ediciones continuas se **fusionan** por clave (`mergeKey`) hasta que el control se suelta (`sealMerge`). Ctrl+Z dentro de un campo de texto usa el undo propio de ImGui; fuera de él, el global.

### 6.2 Guardado
Cambios → entidades "sucias" → guardado diferido (500 ms) en el hilo de I/O. Al cerrar se guarda todo. Borrados van a `.trash/`.

### 6.3 Cambios externos
El watcher detecta altas/cambios/bajas. Sin cambios locales → se recarga (y se limpia el historial). Con cambios locales sin guardar → **conflicto**: la ficha ofrece "cargar la versión de disco" o "conservar la mía"; nunca se pisa en silencio. Las escrituras propias no se confunden con externas.

### 6.4 Renombrar
`renameEntity` reescribe, en un solo paso deshacible, las `[[menciones]]` y los links tipados que apuntaban de forma única al nombre anterior; el archivo se renombra y el `id` no cambia.

### 6.5 Concurrencia
Hilo principal (UI + modelo + índice) · hilo de I/O (escrituras, backups, watcher) · hilo de imágenes. La subida de texturas ocurre en el hilo principal.

### 6.6 Rendimiento medido
Importar el mundo completo: ~80 ms (Release). Abrir 3000 entidades: ~0,8 s en Windows Release (la suite de tests completa tarda <1 s en Linux). **No hace falta caché de índice en disco** a esta escala; si una campaña la supera, se agrega sin tocar el formato.

### 6.7 Pruebas

Tres capas, todas por CTest (`scripts/test.ps1`, `scripts/test-linux.sh`, `scripts/test-linux-docker.ps1`):
1. **Unitarias** (label `unit`, doctest): lógica pura del núcleo, sin ventana.
2. **Propiedades** (también `unit`): generan datos aleatorios con semilla fija y comprueban invariantes: `parse`+`serialize` del documento es idéntico byte a byte (4000 textos), 400 secuencias de operaciones de edición mantienen un texto estable, YAML y entidades hacen ida y vuelta, los backlinks incrementales coinciden con un recálculo completo, la búsqueda encuentra cada entidad, `slugify`/`foldAscii` cumplen su contrato. Ya encontraron un defecto real (orden inestable de backlinks con nombres repetidos).
3. **Interfaz** (label `ui`, opcional con `-DCM_UI_TESTS=ON`): se ejecuta la app con `--script` sobre una copia de `tests/fixtures/mini` y se compara el `.md` resultante con `*.expected.md`. Usa comandos de alto nivel (`ui select`, `ui rich.activate`, `ui rich.format`) más teclado/texto reales, así que no depende de coordenadas ni de DPI. Cada corrida usa `--user-data` aislado. Encontró un defecto real (Esc revertía el texto escrito).

**Por qué no otro framework:** doctest compila mucho más rápido que Catch2/GoogleTest y alcanza para esta lógica; Boost.UT exige C++20 con menos adopción. Para la UI existe el **Dear ImGui Test Engine** oficial, pero su licencia es gratuita solo para uso personal, educativo, código abierto y pequeñas empresas y de pago para empresas más grandes (no se encontraron los umbrales): **antes de adoptarlo para un producto comercial hay que leer su `LICENSE.txt`**. El arnés propio no tiene esa dependencia.

---

## 7. Paneles

Navegador (filtros por tipo/etiqueta/texto, arrastrar a un mapa) · Ficha (retrato, campos por tipo, alias/etiquetas, conflictos) · Notas (editor con autocompletado de `[[` + vista previa) · Relaciones (tipadas, menciones, backlinks) · Mapa (+ inspector) · Vista de jugadores · Party · Iniciativa · Grafo · Paleta Ctrl+K · Configuración · Diagnóstico.
Disposición por defecto con DockBuilder (restablecible desde *Ver*). Temas: oscuro, claro, pergamino.

---

## 8. Mapas

Pan/zoom (rueda, botón central, Alt+arrastre), herramientas: mover, mano, lápiz, borrar, pin, ficha, regla, niebla (pincel y rectángulo, revelar/ocultar), grilla cuadrada/hexagonal con imán, escala calibrable con la regla, capas visibles, arrastrar entidades desde el Navegador (lugar/facción → pin; PJ/monstruo → ficha con barra de PV).
**Vista de jugadores**: ventana aparte (multi-viewport) que oculta pins/fichas ocultos o en zona con niebla, niebla opaca, puede **seguir la vista del DM**, mostrar un retrato/handout, pausar y pasar a pantalla completa en otro monitor.
**Mapas hexagonales** (diseño esquemático del mundo, sin imagen de fondo): `MapDoc.hex` (`map/HexMap`) guarda una grilla de `cols × rows` celdas «flat-top / odd-q»; cada celda son 2 caracteres, bioma + elemento (`gF` = *greenlands forest*) más una rotación 0–5 (múltiplos de 60°, para los ríos; clave `rot` solo si hay alguna), y se dibuja con su tile. El sidecar `.map.json` lleva la clave `hex` (`cols`, `rows`, `size` = radio en px, `tiles` = carpeta relativa al proyecto, `cells` = una cadena por fila); `imageW/imageH` se derivan del tamaño de la grilla (`syncHexExtent`), así que pins, trazos (ríos, caminos, rutas marítimas), regla (km por hexágono) y undo funcionan igual que en un mapa de imagen. Herramientas **Terreno** (B; pincel de radio 0–4, aplica bioma, elemento o ambos; Ctrl+clic toma el tile) y **Rellenar** (G; zona contigua de celdas iguales); inspector con paleta de biomas y de elementos con miniaturas, tamaño de la grilla, km por hexágono, carpeta de tiles y exportación PNG («con tiles» a ~4096 px, o guía de colores planos / con líneas en `assets/`). `HexTileAtlas` (`ui/HexTiles`) decodifica los 162 tiles en un hilo, los reduce a media resolución y los empaqueta en una sola textura; lejos del mapa (< 7 px de radio) se dibuja el color medio del tile. **Dos juegos de tiles** (`MapHex.style`, `HexStyle` en `map/HexMap`): `classic` (`<n>-<bioma>_<elemento>.png`, hexágonos «flat-top / odd-q», 6 biomas × 27 elementos, con agua) y `martins` (`<familia>_<NN>_<nombre>.png`, «pointy-top / odd-r», 4 familias × 20 variantes, sin mar: se dibuja plano; los archivos se resuelven por prefijo al escanear la carpeta). Las coordenadas de celda se escriben como en una planilla (`AB12`: `MapHex::cellName/parseCellName`; se ven abajo a la izquierda con la herramienta Terreno). Los pins con icono `label` son solo texto (con poco zoom solo se muestran los nombres en MAYÚSCULAS). Nuevos iconos de pin: capital, aldea, puerto, faro, torre, templo, ruina, cueva, volcán, guarida, tormenta, remolino, arrecife, naufragio. **Hover**: al pasar el cursor por un hexágono se ve qué terreno es (`HexStyle::describe`: «Llanura», «Pantano», «Montañas»…), su coordenada, las entidades vinculadas a ese hexágono y, si hay un overlay activo, qué zonas lo alcanzan; un tile singular (`HexFeature.landmark`: ciudad, torre, ruinas, cueva…) sin entidad vinculada lo avisa. **Zonas de influencia** (`MapHex.zones`, `MapZone`: un nivel 0–3 por celda; 3 = dominio, 2 = influencia fuerte, 1 = presencia): overlay activable por zona desde el inspector, con relleno por nivel y contorno donde la zona termina; el generador crea una por Soberano. Con poco zoom los pins con ficha muestran solo el icono. Teclas `[` y `]` rotan el tile del pincel. Comandos de prueba: `ui map.view <zoom> <x> <y>`, `ui map.tool terrain|fill|pin|select`, `ui map.paint|map.fill <col> <fila> [bioma] [elemento]`, `ui map.zones all|none|<id>`, `ui map.hover <col> <fila>` (el ratón simulado no sirve en una ventana sin foco: usa la posición real del cursor). **Ayuda → Acerca de…** lista los créditos de terceros (tiles de C. Martins, CC BY; ImGui, SDL3, FreeType, nlohmann/json, stb, Roboto): la lista está en `kCredits` de `ui/Workspace.cpp`. **Zonas editables:** herramienta Zonas (tecla Z; pincel o relleno de región, nivel 1–3, Ctrl+clic toma zona y nivel) vía `MapHex::paintZone/fillZone`; cada hexágono es de un único Soberano (pintarlo se lo quita al anterior) y los bordes se asumen en disputa. `generar_mundo.py` conserva las zonas del mapa existente salvo `--zones`.
**Imágenes grandes**: se cargan reducidas a ≤ 8192 px con mipmaps (no hay pirámide de tiles; ver §12).

---

## 9. Texto y links

El panel **Notas** tiene cuatro modos: **Visual** (por defecto), **Markdown** (texto crudo con ajuste de línea), **Dividido** (crudo + vista previa) y **Lectura**. En todos, al escribir `[[` aparecen sugerencias (clic o Tab = primera). Los enlaces se ven azules (existe), rojos (roto → crear la entidad) o ámbar (ambiguo → usar el id), con tooltip de resumen. Navegación atrás/adelante (Alt+←/→).

### 9.1 Editor visual WYSIWYG

El documento se muestra formateado (títulos, **negrita**, *cursiva*, `código`, listas, citas, tablas, imágenes, enlaces) y **se edita en el lugar, sin ver marcadores de Markdown**: el texto del bloque activo se dibuja ya formateado, con cursor, selección y estilos en vivo. El archivo sigue siendo Markdown puro.

**Arquitectura (tres capas):**
1. **Bloques** (`doc/Document`): el Markdown se divide en bloques (párrafo, título, ítem de lista, cita, código, tabla, imagen, línea). `parse` + `serialize` devuelve el texto original **byte a byte** (también con los `.md` reales del mundo), así que abrir una nota y no tocarla nunca la reescribe. Cada bloque se ve como *prefijo* (`## `, `- `, `3. `, `> `) + *contenido en línea*.
2. **Texto con formato** (`doc/Inline`): modelo por carácter (negrita/cursiva/código, enlaces `[[ ]]` y `[](url)`, imágenes en línea como átomos). `parse` usa la misma gramática que el renderizador y `serialize` emite Markdown canónico (espacios fuera de los marcadores, escapes solo cuando hacen falta, sin marcadores ambiguos). Garantía probada con fuzzing: `parse(serialize(m)) == m`.
3. **Motor de edición** (`ui/RichEdit`): layout propio con ajuste de línea y fuentes reales (Roboto Regular/Bold/Italic/BoldItalic + Cousine), cursor con parpadeo, selección con teclado y ratón (clic, doble clic = palabra, triple = todo, arrastre, Mayús+clic), portapapeles, entrada de texto de SDL (acentos, `ñ`, `¿`), estilo "pendiente" (Ctrl+B sin selección). El editor se registra como elemento activo de ImGui, de modo que la navegación por teclado y los atajos globales no lo pisan. El **contenedor** (viñetas, sangría, título, barra de cita) lo dibuja el mismo renderizador de lectura (`MarkdownCtx::inlineOverride`), por eso no hay saltos visuales al pasar de leer a editar.

**Qué se puede hacer:**
- *Edición*: Enter divide el bloque (continúa listas y numeración; en un ítem o cita vacíos, sale), Retroceso al inicio fusiona o quita el formato del bloque, Supr al final trae el bloque siguiente, ↑/↓ cambian de bloque en los bordes, Tab/Mayús+Tab sangran listas, Esc cierra, el clic coloca el cursor **donde se hizo clic**, pegar varios renglones los reparte en párrafos.
- *Atajos tipo Markdown* al escribir un espacio al comienzo de un párrafo: `# `…`###### ` (título), `- `/`* `/`+ ` (lista), `1. ` (numerada), `> ` (cita).
- *Menú "/"*: un párrafo que empieza con `/` ofrece insertar bloques (se filtra por nombre en español, en inglés y por palabras clave; Enter = el primero).
- *Enlaces*: escribir `[[` abre sugerencias (clic o Tab); escribir `[[Nombre]]` completo lo convierte en enlace al cerrar con `]]`; Ctrl+clic abre la entidad.
- *Formato*: barra (B, I, código, `[[ ]]`, T1–T3, párrafo, listas, cita, código, línea, tabla, imagen), Ctrl+B / Ctrl+I.
- *Tablas*: se editan por celdas (Tab pasa a la siguiente), con botones para agregar/quitar filas y columnas.
- *Bloques*: asa a la izquierda de cada bloque (clic = menú; arrastrar = reordenar). *Undo*: Ctrl+Z / Ctrl+Y a nivel de documento.
- Los bloques de **código**, **imagen** y **línea** se editan como texto plano (no tienen formato en línea).

**Documento único (estilo Google Docs, 2026-11-18):** aunque el modelo sigue siendo por bloques, para el usuario el documento es **uno solo**.
- *Todos* los bloques de texto se dibujan con el mismo motor (`drawRichStatic` para los que no tienen el cursor, `drawRichEdit` para el que lo tiene), así que la geometría de cada carácter se conoce siempre (`RichGeom`, con layout cacheado por bloque).
- El **ratón** lo resuelve el espacio de trabajo (`WorkspaceRichText`), no el bloque: clic, arrastre (con desplazamiento automático en los bordes), doble clic = palabra, triple clic = párrafo, Mayús+clic = extender. Un clic simple sobre un enlace de un bloque que no se edita lo sigue.
- La **selección** puede cruzar bloques (`NotesState::rng`): se dibuja continua (con marca de salto de párrafo), y funcionan Retroceso/Supr, escribir (reemplaza), Enter, Ctrl+C/X/V, Ctrl+B/I, Mayús+←/→/↑/↓/Inicio/Fin, Esc, Ctrl+A (documento entero) y los botones de formato/bloque de la barra (se aplican a todo el rango).
- Las operaciones viven en `doc/RangeOps.cpp` (`Document::deleteRange/copyRange/pasteClip/toggleRange/convertRange`), independientes de la interfaz y con tests unitarios (`tests/test_range.cpp`).
- El **portapapeles interno** (`doc::Clip`) conserva bloques, estilos y enlaces; se usa cuando el texto del portapapeles del sistema coincide con el último copiado (se normaliza `\r\n`), y si no, se pega como texto plano repartido en párrafos.
- Detalle que costó un día: mientras el editor es el elemento activo de ImGui, `IsWindowHovered()` devuelve falso; todo hit-test del documento usa `ImGuiHoveredFlags_AllowWhenBlockedByActiveItem`.

**Completado después (2026-11-18):** Tab/Mayús+Tab con selección entre bloques sangra/desangra todos los ítems de lista (`Op::RangeIndent`, solo toca prefijos); Ctrl+Mayús+←/→ avanza por palabra y cruza bloques (`moveFocus` tipo 3, `richWordLeft/Right`); **arrastrar y soltar** el texto seleccionado (`NotesState::Dnd`, `Op::DragMove`): pulsar dentro de la selección y mover >5 px arrastra, aparece una barra de inserción, soltar mueve (con Ctrl, copia) en **un único paso de deshacer** y deja lo soltado seleccionado; Esc cancela; un clic sin mover colapsa la selección. **IME:** la app fija `SDL_HINT_IME_IMPLEMENTED_UI="composition"`, guarda el `SDL_EVENT_TEXT_EDITING` (`richSetPreedit`) y el editor dibuja la composición subrayada en el cursor; los candidatos los muestra el sistema. Corregido de paso: `RichEditState::wantAnchor` no se consumía (doble clic / Mayús+clic en un bloque inactivo perdían la selección). Tests: `doc_range_tab`, `doc_word_extend`, `doc_dnd_move`, `doc_ime_preedit` (comando de script `preedit <texto>`).

**Vista de Lectura (2026-11-18):** ya no usa `renderMarkdown` suelto sino el mismo documento único en solo lectura (`NotesState::readOnly`, `drawRichEditor` con `ro`): sin barra de herramientas ni asas, nunca hay bloque activo y la selección es siempre un rango (`applySelect` con `ro`). Se puede seleccionar con ratón (arrastre, doble/triple clic, Mayús+clic), con teclado (Mayús+flechas, Ctrl+A), copiar con Ctrl+C (internamente conserva formato) y seguir enlaces con un clic. Se ignoran todas las teclas de edición. El panel derecho del modo Dividido y las notas vacías siguen usando `renderMarkdown` (sin selección). Los escenarios `read_*` se ejecutan con `--notes preview` (`NOTES` en `run_ui_test.cmake`). **Menú contextual:** clic derecho sobre el texto abre Copiar / Cortar / Pegar / Seleccionar todo (en Lectura solo Copiar y Seleccionar todo). Sobre lo seleccionado conserva la selección; fuera de ella coloca el cursor. Comando de script `rclick x y`; escenario `read_context_copy`. **Aviso de pruebas:** los escenarios con ratón pueden fallar de forma intermitente si el puntero físico del usuario está lejos de la ventana (el backend de ImGui usa la posición global del ratón); para correrlos, dejar el puntero sobre la ventana (p. ej. en 300,300) y no moverlo.

**Límites conocidos:** el texto de un bloque se normaliza a una sola línea lógica al editarlo (los saltos de línea "blandos" del Markdown fuente pasan a ser espacios); la preedición de IME se probó con eventos simulados, no con un IME real, y las fuentes incluidas no tienen glifos CJK (se ven recuadros hasta agregar una fuente); no se arrastra texto hacia fuera de la ventana ni desde otras aplicaciones; y el emoji fuera del plano básico no se escribe (ImGui usa 16 bits por carácter).

---

## 10. Fases

### Fase 0 — Esqueleto ✅
- [x] CMake + FetchContent (SDL3 3.4.20, ImGui docking, FreeType, nlohmann/json, stb, doctest)
- [x] Ventana SDL3 + OpenGL 3.3 core + ImGui con docking y multi-viewport
- [x] Logging, rutas UTF-8, manifest Windows (UTF-8 + DPI)
- [x] Fuente embebida (Roboto) + escala DPI
- [x] Presets Windows/Linux · **compila y pasa los tests en Linux** (Ubuntu 24.04, GCC 13.3, Docker)

### Fase 1 — Proyecto y store ✅
- [x] Crear/abrir proyecto · `campaign.yaml`
- [x] YAML propio + frontmatter determinista (preserva claves desconocidas)
- [x] Escaneo y escritura atómica; hilo de I/O
- [x] Índice en memoria · undo/redo con fusión · guardado diferido
- [x] Backup rotativo · watcher · conflictos

### Fase 2 — Entidades ✅
- [x] Navegador por tipo con filtros · ficha generada por tipo (`FieldDefs`) · CRUD con undo
- [x] Retratos (decodificación en hilo, miniaturas en `.cache/thumbs`)
- [x] Etiquetas y alias

### Fase 3 — Búsqueda y links ✅
- [x] Índice invertido sin acentos con prefijos · paleta Ctrl+K
- [x] Relaciones tipadas editables · backlinks incrementales

### Fase 4 — Notas markdown ✅
- [x] Editor + vista previa · autocompletado de `[[` · renombrar con cascada · links rotos/ambiguos + "crear entidad"

### Fase 5 — Mapas ✅
- [x] Visor, grilla (cuadrada/hex), pins con entidad, dibujo, fichas, regla + calibración
- [x] Imágenes grandes: reducción a 8192 px + mipmaps (sin tiles)

### Fase 6 — Vista de jugadores y niebla ✅
- [x] Segunda ventana · niebla (pincel/rectángulo, deshacible) · handouts · pantalla completa

### Fase 7 — Party ✅
- [x] Tabla de PJ (PV con barra, CA, condiciones, daño/curación, descanso largo)
- [x] Iniciativa: d20 + bonus, orden, turnos y rondas, monstruos numerados, encuentros guardados
- [x] Integración con mapas (agregar party/combatientes como fichas; barra de PV en la ficha)

### Fase 8 — Grafo ✅
- [x] Layout de fuerzas, filtros por tipo y por tipo de enlace, vecindario de N saltos, resaltado, arrastre de nodos

### Fase 9 — Importador del mundo existente ✅
- [x] `world/*.md` → 244 entidades (46 NPC, 30 lugares, 28 facciones, 31 monstruos, 40 sesiones, 68 lore…)
- [x] Retratos desde `images/` por nombre · ~890 enlaces automáticos · fusión de duplicados entre archivos · reimportar no duplica (ids estables)

### Fase 10 — Pulido ✅
- [x] Temas, atajos configurables, escala de interfaz
- [x] Exportar libro en Markdown y PDF (pandoc + typst; verificado en Windows)
- [x] ZIP con CPack · ícono de ventana · versión en el título
- [x] 24 tests (parser, índice, comandos, proyecto, mapas, encuentros, importador, rendimiento)
- [x] Caché de índice: **no necesaria** (§6.6)

### Fase 11 — Editor visual WYSIWYG ✅
- [x] Etapa 1: modelo de documento por bloques con roundtrip exacto, barra de formato, asa de bloque
- [x] Etapa 2: cursor donde se hace clic, fuentes reales en negrita/cursiva (Roboto), menú "/", tablas por celdas
- [x] Etapa 3: texto con formato por carácter (`doc/Inline`) y motor propio (`ui/RichEdit`): sin marcadores visibles, selección, portapapeles, atajos tipo Markdown, `[[` con conversión automática, pegado multilínea
- [x] Verificado con entrada simulada (`--script`) en 19 escenarios y con tests de propiedades del modelo
- [x] Documento único: selección que cruza bloques (ratón y teclado), copiar/cortar/pegar con formato, formato sobre el rango (§9.1). 10 tests unitarios + 10 escenarios de UI nuevos
- [ ] Composición de IME (ver §9.1 y §12)

### Fase 12 — Localización (español / inglés) ✅
- [x] Módulo `i18n` (`TR("texto en español")`): la clave es el texto en español; inglés vía tabla (`i18n/Strings.cpp`, ~410 entradas, generada desde `scripts/i18n/strings_en.py`)
- [x] Idioma "Automático" (sigue al sistema; inglés si el sistema está en inglés, español en cualquier otro caso) o fijo; se cambia **en caliente** desde *Ayuda → Idioma* o *Configuración*, y se guarda en los ajustes
- [x] Títulos de ventana y popups con identificador estable (`Traducción###Español`): cambiar de idioma no rompe la disposición de paneles guardada
- [x] Contexto de traducción (`Ficha@@token`) para el mismo texto con significados distintos
- [x] Núcleo traducido: tipos de entidad, campos y relaciones por defecto, etiquetas del historial de deshacer, errores, exportador, resumen del importador
- [x] `--lang es|en` para forzar el idioma de una ejecución; los escenarios de UI usan español salvo los `*_en`
- [x] Pruebas: **un test escanea el código fuente** y falla si algún `TR("…")` no tiene traducción; integridad de la tabla (claves únicas, mismos `%d/%s`, espacios de borde); comportamiento de `tr`, `winTitle`, `##id` y `@@contexto`
- Los **datos de la campaña no se traducen** (nombres de entidades, valores de campos como "vivo/muerto", contenido importado): son del usuario y se guardan tal cual.

---

## 11. Riesgos y mitigaciones

| Riesgo | Mitigación |
|---|---|
| Rich text limitado en ImGui | Markdown propio (sin selección de texto ni cursiva real: se tiñe) |
| Mapas enormes | Reducción a 8192 px + mipmaps; tiles si hiciera falta |
| IME / acentos | Fuente con Latin extendido; el diagnóstico tiene un campo de prueba |
| Pérdida de datos | Escritura atómica, backups rotativos, papelera, git recomendado |
| Ediciones externas | Watcher + conflictos explícitos |
| Renombrar rompe links | `id` estable + cascada deshacible |
| YAML complejo | Subconjunto documentado (sin anclas ni escalares de bloque; errores claros) |
| Portabilidad | Sin APIs de SO en el núcleo; verificación en Docker/Ubuntu |

---

## 12. Pendiente / no verificado

Lo siguiente **no se pudo comprobar automáticamente** y conviene probar a mano:
- [ ] Interacción real con ratón/teclado (arrastres en el mapa, clic en enlaces, autocompletado con Tab). Se verificó la **renderización** de cada panel con capturas y la lógica con tests, pero no los gestos.
- [ ] Entrada de texto con IME y teclados no latinos.
- [ ] Editor visual: arrastrar para reordenar bloques (el menú Subir/Bajar sí se probó), selección con el **ratón** (arrastre, doble y triple clic) y teclados reales con IME. Las teclas, el texto y el cursor por clic se probaron con entrada simulada; el arrastre de selección y el parpadeo se vieron en capturas pero no con un dispositivo real. La preedición de IME está implementada pero solo se probó con eventos simulados (falta un IME real y una fuente CJK). La selección entre bloques con ratón sí se probó con arrastres simulados y un clic real del sistema operativo, y con 249 notas reales (clics, arrastres, copiar/pegar, deshacer) sin cuelgues.
- [ ] Localización: se verificó visualmente la interfaz en inglés (paneles, menús, barra de estado) y con escenarios de UI; no se revisó cada diálogo emergente (importación, conflictos, confirmaciones) en ambos idiomas. Los textos largos en inglés pueden desbordar anchos pensados para español.
- [ ] El texto de la ayuda de línea de comandos (`--help`) y los mensajes de registro (`logger`) están solo en español: no son interfaz.
- [ ] Linux: la última verificación completa (compilación + tests) fue tras la etapa 1. Las pruebas de propiedades, los tests ampliados y los escenarios de UI **no se corrieron en Linux** (se dejó para cuando se pida: `scripts/test-linux-docker.ps1 [-Ui]`). La parte `ui` en Linux depende de xvfb + Mesa y no se verificó nunca.
- [ ] HiDPI > 100 % y arrastrar paneles entre monitores; pantalla completa en un segundo monitor.
- [ ] Ejecutar la GUI en Linux (compila y pasan los tests, pero no hay pantalla en el contenedor).
- [ ] Exportar PDF en Linux (depende de pandoc/typst).
- [ ] macOS (no se intentó).

Mejoras candidatas: pirámide de tiles para mapas > 8192 px · selección de texto en la vista previa · fuente en negrita/cursiva reales · caché de índice si una campaña supera ~10 000 entidades · watcher nativo (`ReadDirectoryChangesW`/`inotify`) · escuchar cambios de `*.map.json` externos · tipos de entidad personalizados editables desde la UI.

---

## 13. Registro de cambios

| Fecha | Cambio |
|---|---|
| 2026-11-17 | Creación: stack C++/SDL3/ImGui, modelo de datos, fases 0–10 |
| 2026-11-17 | Decisión: SDL3 (última) + OpenGL 3.3 core; se descarta SDL_GPU |
| 2026-11-17 | Decisión: persistencia 100 % texto plano (Markdown + frontmatter YAML + JSON), sin SQLite |
| 2026-11-17 | Decisión: Windows **y Linux** obligatorios; CMake + presets; FetchContent con versiones fijas |
| 2026-11-17 | Fase 0 implementada y verificada (Windows) |
| 2026-11-17 | Fases 1–10 implementadas. Cambios respecto al diseño: YAML propio (no rapidyaml/yaml-cpp); niebla guardada como operaciones JSON (no PNG); watcher por sondeo (no nativo); grafo y markdown propios (no imnodes/imgui_markdown); reducción de imágenes en lugar de tiles; sin glad (la niebla es una textura, no un shader); fuente Roboto embebida |
| 2026-11-17 | Verificado: 24 tests OK en Windows y Linux (Ubuntu 24.04/GCC 13); capturas de todos los paneles; exportación PDF en Windows |
| 2026-11-17 | Editor visual por bloques (etapa 1 de un WYSIWYG): `doc/Document` con roundtrip exacto, edición en el lugar, barra de formato, asa de bloque, cursiva sintética y fuente monoespaciada. Decisión: se llega al WYSIWYG por etapas (§9.1). Nuevo `--script` para probar gestos con entrada simulada. 34 tests / 286 aserciones |
| 2026-11-17 | Editor visual: etapas 2 y 3 (WYSIWYG real). Nuevos `doc/Inline` (texto con formato por carácter, serialización canónica) y `ui/RichEdit` (layout, cursor, selección, portapapeles, `[[` automático) más cursor por clic, menú "/", atajos Markdown, tablas por celdas, pegado multilínea y Roboto bold/italic reales. Decisión: motor propio sobre ImGui (no vista web). Encontró un defecto de serialización (marcadores `****` ambiguos) antes de llegar a la UI |
| 2026-11-18 | Notas: vista **Lectura por defecto** con botón *Editar* (Visual / Markdown / Dividido) y *Listo*; los enlaces se siguen con clic simple (se quitó Ctrl+clic). Corregido el bloqueo del editor: con un bloque activo los clics fuera de él no se detectaban (`IsWindowHovered` es falso mientras el editor es el elemento activo). El log se guarda también en `%APPDATA%\\GMLedger\\gml\\log.txt` |
| 2026-11-18 | **Documento único estilo Google Docs** (§9.1): todos los bloques de texto con el mismo motor, ratón resuelto a nivel de documento, selección que cruza bloques, portapapeles interno con formato, Ctrl+A = documento entero. Nuevos `doc/RangeOps.cpp` (+ `tests/test_range.cpp`) y `RichGeom`/`drawRichStatic` en `ui/RichEdit`. 78 tests unitarios + 32 escenarios de UI |
| 2026-11-17 | Localización español/inglés (Fase 12): módulo `i18n` con claves en español, cambio en caliente, ids de ventana estables, contexto `@@`, `--lang`, generador `scripts/i18n/update.py` y test que escanea el código fuente. 68 tests unitarios + 21 escenarios de UI |
| 2026-11-17 | Estrategia de pruebas (§6.7): 52 casos unitarios con tests de propiedades (~48 000 aserciones) + 7 escenarios de UI con comparación de archivos; scripts de ejecución para Windows, Linux y Docker. Correcciones halladas por los tests: orden estable de backlinks, Esc ya no revierte el texto escrito en un bloque, sacar un ítem de lista lo separa con línea en blanco |
| 2026-11-18 | Renombre a GM Ledger (ejecutable `gml`, librería `GMLCore`, tests `GMLTests`; datos de usuario en `GMLedger/gml`). El código pasó a la raíz y el mundo a `data/`. Los .md del mundo se renombraron al inglés (`Archivo/` → `world/`, `Registro.md` → `DecisionLog.md`, etc.), llevan frontmatter YAML y el importador lo descarta (`stripFrontmatter`) y lee los nombres nuevos |
| 2026-11-18 | Migración a **una entidad = un .md**: `data/world/` es ahora un proyecto de GM Ledger generado con el importador (244 entidades: 46 NPC, 30 lugares, 28 facciones, 31 monstruos, 40 sesiones, 68 lore, 1 nota; 5 retratos). Los documentos por tipo pasaron a `data/source/` (el proyecto no puede contener los .md de lectura: el store escanea todo `.md` recursivamente). Importar un mundo ahora toma la carpeta con los .md directamente (`<carpeta>/*.md` + `<carpeta>/images/`). Pendiente: las listas de sesiones del frontmatter (nivel, lugar, tipo) no se vuelcan aún a campos de la entidad |
| 2026-11-18 | Nuevo tipo de entidad **`adventure`** (carpeta `adventures/`): campos `order` (orden de juego sugerido), `levels` y `status`; las dependencias son enlaces tipados `requires` (nuevo tipo de enlace «Requiere»), así que una aventura puede no requerir nada, requerir una o varias, y dos aventuras que requieren la misma pueden jugarse en cualquier orden. La sesión suma el campo `adventure` (referencia a la aventura). En `data/world/` las 40 sesiones se agruparon en 15 aventuras (A01 «La deuda de la Marea» … A15 «La caída de Aeluthor»); el orden y las dependencias son una propuesta (A05 y A06 son paralelas; A12 reúne S31–S34 y sus tres últimas sesiones son intercambiables). Las aventuras no están en `data/source/`, así que reimportar no las recrea |
| 2026-11-18 | `CampaignOutline.md` repartido: lo que depende de una sesión (reliquias, testigos, traiciones, dilemas morales, muertes posibles) pasó a las secciones de cada aventura; lo general se reunió en `lore/00-outline.md` («Outline de la campaña»: tabla de aventuras con su orden y dependencias, premisa, objetivo, Cláusula, geografía, estructura, indicadores, hilos, reacciones de los Soberanos, variantes y **Pendiente**, que el importador omitía). Se borraron los 11 lore que ahora viven ahí |
| 2026-11-18 | Se comparó `data/source/` con `data/world/` fragmento a fragmento. Lo que faltaba se agregó: las listas «Pendiente» de cada documento (en `lore/00-outline.md`, por tema) y `lore/01-guides.md` («Guías y convenciones»: cómo leer personajes, convenciones de mazmorras, roles de enemigos, consejos de prompts). Lo demás ya estaba en las entidades; `source/` queda como archivo prescindible |
| 2026-11-18 | Se borró `data/source/` y se **quitó el importador** (`Importer.cpp/.h`, opciones de menú «Importar mundo…» / «Nuevo proyecto con el mundo…», reporte de importación, `--import-world`, ajuste `world_dir`, `autolinkEntities`). `data/world/` es la única fuente del mundo de campaña. Los tests del importador se reemplazaron por uno que abre `data/world` (sin avisos, 40 sesiones con aventura válida, 15 aventuras con dependencias que resuelven y sin ciclos). `Setting.md` y `DecisionLog.md` siguen siendo documentos aparte, no portados a entidades |
| 2026-11-18 | Se borró `data/Campaign.md` tras migrar lo que faltaba: el capítulo «Voces y manías» pasó a una sección «Voz y manías» (aspecto, voz, manía, frase típica) en la ficha de cada uno de los 39 personajes, y las notas sobre los Soberanos y su combate a `lore/01-guides.md`. El resto ya estaba en `world/`. Quedan `Setting.md` y `DecisionLog.md` fuera del proyecto |
| 2026-11-18 | **Setting.md → entidades, etapa 1 (PNJ).** Las 587 líneas de PNJ de los capítulos (reinos, Marcas Rotas, Pueblos y aldeas, Dramatis personae, Dorados, Siete Lámparas…) pasaron a `npcs/`: 545 fichas nuevas (campos `alignment` bueno/neutral/malo y `location` tomado del Índice de PNJ o del encabezado; etiquetas de región y alineamiento) y 34 fusionadas como sección «Ambientación» en fichas que ya existían. Quedan 795 entidades. Pendiente (etapas 2–5): facciones y religiones, lugares (reinos, pueblos, atlas, capitales), bestiario/objetos/Siete Lámparas, resto como lore; el campo `location` de los PNJ apunta a lugares que se crearán en la etapa 3 |
| 2026-11-18 | **Setting.md → entidades, etapas 2–5, y borrado de `Setting.md`.** Facciones y religiones (52, fusionadas por nombre sin importar el artículo), lugares (reinos, ciudades, pueblos y aldeas, posadas, ruinas, guías de capitales, tierras libres, sitios de aventura y los puntos del atlas), bestiario (monstruos), objetos/reliquias/documentos/sustancias (`item`), Siete Lámparas y dossiers (fusionados en la ficha del personaje), Dorados, y el resto como `lore` (un ## = una ficha). Los prompts de imagen se pegaron como sección «Prompt de imagen» en la ficha de cada personaje, lugar u objeto. En el idioma infernal solo se agregó lo que faltaba. Los PNJ nombran su lugar en el campo `location` (los de nivel reino se omitieron: ya están en las etiquetas). Se quitó la clave `source:` de las fichas (apuntaba a documentos que ya no existen). Total: 1554 entidades. Comparación de cobertura contra el libro: todo el contenido está; solo faltan encabezados, que son los nombres de las fichas. Quedan ambigüedades heredadas del importador: reinos (lugar/lore), Aeluthor (lore/npc), Eco y Gigante de Ceniza (lugar/monstruo), Rescoldo/Kolgrim, Kaptum, Hermana Calma/Orimiel |
| 2026-11-18 | **Las sesiones pasan a vivir dentro de cada aventura.** Se borró `sessions/`: cada aventura contiene sus sesiones como secciones `## S<n>. Título` (con «Qué se gana»), y los enlaces `[[S12]]` del resto del mundo ahora apuntan a la aventura (`[[La red de la Marea\|S12]]`). El tipo `session` sigue existiendo en la app (campo `adventure`), pero el mundo real ya no lo usa; el test del mundo real verifica que las 40 sesiones aparezcan una sola vez dentro de alguna aventura. Se resolvieron las ambigüedades de nombre heredadas: el lore de cada reino se fusionó en su lugar, el combate de Aeluthor en el NPC, Kaptum (monstruo) en el NPC, Orimiel en Hermana Calma, y se renombraron «El Eco (posada)» y «Gigante de Ceniza (colina)». Nuevo `lore/00-summary.md`: resumen de toda la campaña, de principio a fin. 1506 entidades |
| 2026-11-18 | **Facciones reorganizadas: de 50 a 7.** Las siete (La Vigilia de la Pluma, Los Sin Sello, La Cofradía de los Espejos, Los Signatarios, Los Fieles del Trono, Los Contratados y Los Antiguos) operan en los cinco reinos y son una capa de política por encima de los Soberanos. Cada una tiene un objetivo, hasta tres ramas (enfoques distintos) y una sección «Presencia por reino»; los 50 grupos anteriores quedan como ramas y presencias locales (con su ficha original en «Grupos locales (detalle)») y sus nombres como alias de la facción, así que ningún enlace se rompió. Nuevo `lore/politica-de-facciones.md` (relaciones entre facciones y cómo se mueven por acto). Efectos: los PNJ jefes de grupos ganaron `member_of` / `leads` (44 PNJ), se fusionaron tres duplicados (Kolgrim, Pirishtum, Skarnulf) y se corrigieron 12 etiquetas `aliado` de PNJ que en realidad son antagonistas o ambiguos; la reputación pasa a llevarse con las siete facciones (reglas, outline, Acto II y notas de las aventuras 4 y 8 actualizados). 1461 entidades |
| 2026-11-18 | **Campo `imagePrompt` en las entidades.** Cada ficha de PNJ, objeto, monstruo, lugar, facción y aventura lleva en el frontmatter (clave de primer nivel, preservada por la app en `Entity.extra`) un prompt en inglés para ComfyUI, en estilo Dragonbane (tinta y acuarela, paleta cálida). Se eliminaron las secciones `## Prompt de imagen` de los cuerpos (133 fichas). `lore/` y `notes/` no lo llevan. |
| 2026-11-19 | **Aventuras ordenadas por `order`.** `Index` usa como clave de orden de las listas `sortKeyOf`: las aventuras van por su campo `order` (sin orden, al final) y luego por nombre; el resto de los tipos sigue por nombre. La búsqueda sigue puntuando por el nombre real. Test nuevo en el caso del mundo real. |
| 2026-11-19 | **Aventuras reescritas por escenas y agnósticas de sistema.** Las 15 aventuras dejan de usar sesiones (S1–S40): cada una es una secuencia de escenas numeradas `### <orden>.<n>.` (230 en total), con premisa y verdad detrás, indicadores, mapa de escenas, desafíos «N éxitos antes de M fallos», encuentros con rol + poder, reparto, ramas, qué se gana y cierre. Nuevo `adventures/00-adventure-overview.md` (guía del DJ de la campaña completa). Nuevo `lore/escala-de-poder.md` (rol esbirro/soldado/élite/jefe/evento + poder 1–10, con equivalentes DC20/D&D 5e/Dragonbane) y `lore/escala-de-batalla.md`. Los monstruos pasan a los campos `role`, `power` y `equivalents` (FieldDefs + i18n); los 71 los tienen. Fichas nuevas o reescritas: dungeons como `location` (Almacén 14, Faro de la Sal, Ssilar, Gran Batería, Mesa Mayor, Bosque de Tumbas, Vokhtûrg, Ssimmi-Ish, Ssetharaa, Fundición de Alabanza, Catedral Mayor, La Cima…), ~35 monstruos y varios PNJ e ítems. Todas las referencias `S<n>` del vault se convirtieron en rangos de escenas; el test del mundo real ahora verifica la numeración de escenas y que cada monstruo tenga rol y poder. |
| 2026-11-19 | **Segunda pasada sobre las aventuras.** Se ampliaron las aventuras 3 a 15 con material de mesa por escena (ambiente, líneas de PNJ, trucos, eventos, variantes, qué pasa si falla) y una sección «Ayuda de mesa» por aventura (ritmo, tono y qué recortar si falta tiempo). Rango final: unas 3000 a 5700 palabras por aventura. Se verificó que todas las referencias de escena de fichas, PNJ y lugares apunten a escenas existentes y que no queden enlaces rotos. |
| 2026-11-19 | **Lore unificado: de 264 a 58 entradas.** Las entradas con el mismo prefijo se fundieron en una sola ficha por tema, con una sección por cada ficha original y los nombres viejos como alias (ningún `[[enlace]]` se rompe): Cielo, Abismo y magia; Reglas DC20; guías de cada reino (Oro, Marea, Forja, Podredumbre, Sombra, Marcas Rotas); Historia; Vida cotidiana; Los pueblos; Política entre Soberanos; Etiqueta; Tablas del DJ; Atlas; El Concilio y el Pacto; Equipo; Los Dorados; Secretos; Semillas de aventura; Distancias y viajes; La Tierra Baja; Las Siete Lámparas; Objetos y reliquias; Religiones y cultos; Idioma infernal; Bestiario; Estado de la campaña por actos; Prompts de imagen. |
| 2026-11-19 | **Lugares menores plegados en su ciudad o pueblo: de 475 a 287 fichas de lugar.** Las tabernas, posadas, mercados, plazas, archivos, torres, almacenes, templos y demás comercios o edificios menores pasaron a la sección «Lugares y comercios» de la ciudad o pueblo que los contiene (por la casilla del atlas o por el «taberna de X» de su ficha). Se conservaron aparte las ciudades, aldeas, regiones, mazmorras, los rasgos naturales y todo lugar enlazado desde una aventura. Los nombres viejos son alias del padre (ningún enlace se rompe); el `imagePrompt` de los lugares plegados se descartó. |
| 2026-11-19 | **Segunda ronda de plegado de lugares (de 287 a 203).** Se revisaron uno por uno los 80 lugares sueltos y se plegaron 84 más (por cercanía en el atlas o por pertenecer claramente a una ciudad o pueblo: Aurithor, Lakhkral, Bīt Tāmtim, Solaethim, Bonaelith, Ssehrema, Gulkral, Vokhtûrg, Kûrgdûn y otros), incluidos duplicados (Isla de los Sirénidos, Ruinas de la Casa de Savia, Mina Abandonada del Bosque). Quedaron aparte los rasgos naturales, las ruinas y sitios de aventura con texto propio, y los lugares sin ciudad clara. El test del mundo real ahora exige más de 800 entidades. |
| 2026-11-19 | **Mapas hexagonales.** Nueva capa `MapDoc.hex` (`map/HexMap`) y herramientas Terreno/Rellenar en el panel Mapa para diseñar el mundo con los tiles de `data/Tiles` (6 biomas × 27 elementos, atlas en una textura cargado en un hilo). Exportación PNG (con tiles / guía plana), iconos de pin nuevos, pins `label`, `Project::createHexMap`, comandos `ui map.*` de prueba y 6 tests nuevos (geometría ida y vuelta, vecindad/disco/relleno, JSON, exportación, persistencia con undo). `scripts/worldmap/generar_mundo.py` genera el borrador «Mapa del mundo» (`data/world/maps/`): un Mar de Sal interior, Europa, la península arábiga y parte de Rusia, con otros continentes insinuados. |
| 2026-11-19 | **Mapas hexagonales, segunda vuelta.** Rotación por celda (rot 0–5, dibujo con `AddImageQuad`, exportación con muestreo inverso), segundo juego de tiles («martins», pointy-top, con selector al crear el mapa), coordenadas tipo planilla, **Ayuda → Acerca de…** con créditos, atlas de tiles cargado en un hilo, pins de todos los lugares enlazados a su ficha (el generador los toma de `**Casilla:**`). **Migración de coordenadas:** las 175 fichas de `locations/` y las referencias sueltas de lore y facciones pasaron de la grilla vieja (A–T × 1–16, 40 km) a la del mapa hexagonal (64 × 44, 100 km, p. ej. `AP26`); el Atlas, las ubicaciones de las guías, las distancias y los tiempos de viaje se reescribieron (barco ÷6, tren ÷10: propuesta). Tests: 86 casos, los de hexágonos corren con los dos estilos. |
| 2026-11-19 | **Dos continentes y zonas de influencia.** El mundo pasa a 68×48 hexágonos (más mar en el borde: las coordenadas no cambian), dos continentes (norte y sur, unidos solo por un istmo en las Arenas) rodeados de agua y tres islas chicas al sur; se quitan las «tierras sin cartografiar». Hover en cada hexágono (terreno, coordenada, entidades, zonas) y aviso de lugares singulares sin ficha; el generador baja a terreno cualquier tile singular sin entidad (los anónimos desaparecen). Overlay de **zonas de influencia** por Soberano (`MapHex.zones`). Casillas reubicadas donde el mar cambió (9 fichas), Atlas reescrito. 88 tests. |
| 2026-11-20 | **Zonas sin disputa y editables.** Cada hexágono pertenece a un solo Soberano (el sur y el mar van al más cercano, mín. presencia); herramienta Zonas en el panel Mapa; 9 islas nuevas; sin peligros marinos sueltos (`HAZARDS` vacío hasta tener fichas). 89 tests unitarios |
| 2026-11-20 | **Tiles en capas (classic).** Los 162 PNG compuestos se separaron en 6 fondos (`Tiles/terrain/`) y 27 dibujos con transparencia (`Tiles/features/`), recuperados por regresión sobre los 6 biomas (error medio <1/255). El cargador compone terreno + elemento; el formato del mapa no cambia. El juego «martins» también: 4 fondos en `terrain/` y 79 dibujos en `features/` (recorte aproximado por diferencia con el fondo de la familia: exacto sobre su propia familia, algo sucio sobre otras) |
| 2026-11-20 | **Elementos nuevos, agua libre y «Ver en el mapa».** `classic` pasa a 11 biomas (terrenos de color sólido + borde, con Agua `W`) y 104 elementos (los 27 originales + 77 de `features/`, códigos 0xA1–0xFF guardados en el JSON como Latin-1); el atlas se reparte en varias columnas. Terreno y elemento se combinan sin reglas (el agua ya no fuerza nada). Todos los PNG de `Tiles/` sin transparencia parcial y con paleta corta (cell-shaded). La **casilla de los lugares vive en el YAML** (`fields.cell`), ya no en el cuerpo; botón «Ver en el mapa» en la cabecera de Notas y en la ficha: abre el mapa hexagonal, centra la vista y resalta el hexágono hasta Esc (`Workspace::showOnMap`) |
| 2026-11-20 | **Fichas incrustadas (`![[Nombre]]`).** Una línea que es solo `![[Ficha]]` se dibuja en lectura como bloque plegable con el nombre, el resumen y el cuerpo de esa ficha (abierto si tiene ≤14 líneas) y un botón «Abrir»; la ficha sigue existiendo para ampliarla. Las 129 líneas «**Personajes:**» de los lugares incrustan ahora a sus 400 NPC. En el libro exportado se queda el nombre (cada ficha ya tiene su sección) |
| 2026-11-20 | **Caminos y ríos como rutas.** `MapHex.routes` (`MapRoute`: id, tipo `road`/`river`, nombre, entidad vinculada y la lista de casillas contiguas; en el JSON, `"routes"` con nombres de celda). Se dibujan como curvas con quiebros estables (Catmull-Rom sobre desvíos por tramo) **entre el terreno y los dibujos**: el atlas guarda además los fondos y los dibujos sueltos (filas extra) y, con rutas en el mapa, se pinta terreno → rutas → dibujos. Los caminos no pasan por agua (se detienen al trazar, se parten al dibujar). Herramientas Camino (C), Río (W) y Quitar (X; Ctrl+clic = ruta entera): se elige la casilla inicial (o el extremo de una ruta existente) y se arrastra; Select las selecciona y el inspector muestra nombre/entidad/borrar (Supr). El «Adventure Overview» pasa a tipo `adventure` (orden 0) y 13 documentos de campaña salen de Lore. 91 tests unitarios |
| 2026-11-20 | **Menos NPC y Generador de NPC.** Los NPC bajaron de 588 a 95: solo quedan los que aparecen en aventuras, lore, facciones, objetos o monstruos; los que vivían en un único pueblo pasaron a un renglón descriptivo («**Nombre**: resumen») en la sección «Personajes» de ese pueblo, para crearlos cuando haga falta; los huérfanos de una línea se borraron (siguen en `.backups`). Nuevo `core/NpcGen` (tablas en español con equivalentes en inglés para el prompt; determinista con semilla; probado) y panel «Generador de NPC» (Ver): raza, sexo, edad, reino y alineamiento opcionales; nombre, oficio, aspecto memorable, cómo habla (voz, tic, muletilla), personalidad, quiere, defecto, secreto y gancho; cada rasgo se edita, se fija o se vuelve a sortear; «Crear NPC» arma la ficha (con `imagePrompt`, campo nuevo `sex` y lugar opcional). Los ríos del generador de mundo nacen en montañas o colinas y bajan hasta la costa (`river_cells`). 95 tests |
| 2026-11-20 | **Elementos leídos de la carpeta.** `reconcileHexFeatures` (HexTiles) hace que la lista de elementos de classic coincida con los PNG de `Tiles/features/`: los archivos nuevos reciben un código libre, los renombrados (mismo contenido, o mismo nombre sin el prefijo `familia_NN_`) conservan el suyo, y todo queda en `Tiles/features.json` (código, archivo, hash). La carpeta se vigila cada 2 s y el atlas se reconstruye al cambiar. `HexFeature::file` pasó a `std::string`; un código desconocido se conserva en el mapa en vez de volverse mar. Los 115 PNG miden 238×207 (los 77 de 222×255 se escalaron sin deformar, con alfa binario); una capa de otro tamaño se escala para caber al componerse. La paleta no muestra elementos sin archivo |
| 2026-11-20 | **Generador de mazmorras.** `map/Dungeon` (núcleo, determinista por semilla): de un `DungeonSpec` (salas con nombre, tamaño `s/m/l/xl/hall` o `w×h`, forma `rect/round`, suelo, diseño `pews/aisle/longtable/bridge/cauldron`, `props`, `foes`, `from`, `door`, `flooded`, `stairs`, `note`; tema `stone/mine/crypt/temple/swamp/tides/forge/prison/wood`) coloca las salas con holgura, las une con pasillos (Dijkstra con penalización de giros) y puertas (cerrada/abierta/vano/secreta), reparte mobiliario y fichas de enemigos y deja un vestíbulo de entrada de 4 celdas con la fila de personajes. `ui/DungeonRender` compone el PNG (64 px por celda) con los tiles de `Tiles/Dungeon/` (suelos y muros teñidos por tema, esquinas interiores/exteriores, puertas, objetos); el mapa resultante es un mapa de imagen normal (grilla de 1,5 m, una chincheta por sala `dg-room-N`, fichas `dg-pj-N` y `dg-foe-N` ocultas) y guarda la descripción en `MapDoc.dungeon` para regenerar («Nueva semilla» en el inspector; solo se reemplazan las chinchetas y fichas `dg-*`). Panel «Generador de mazmorras» (Ver) para mazmorras al azar. Modo de línea de comandos `gml --gen-dungeons scripts/dungeons/dungeons.json data/world [--only <ficha>]`: las 16 mazmorras (`kind: mazmorra`) tienen su plano en `assets/dungeons/`, su mapa en `maps/` y una leyenda de salas entre `<!-- plano:inicio/fin -->` en la ficha del lugar (se reescribe al regenerar). 97 tests |
| 2026-11-21 | **Editor de planos de mazmorra.** Sobre los mapas generados: el plano completo se guarda en `MapDoc.dungeon.plan` (`dungeonPlanToJson`: suelos y zonas como cadenas de un carácter por celda, puertas y objetos como listas; los mapas anteriores lo reconstruyen al primer retoque desde la descripción, que lo reproduce idéntico). Reutiliza la infraestructura del editor hexagonal: **no hay herramientas nuevas**, los botones Terreno (en mazmorras se llama «Plano», B) y Rellenar (G) se enrutan a `Workspace::dungeonApplyTool` si el mapa tiene `dungeon`; comparten el radio del pincel (`hexBrush`, cuadrado), el undo por pincelada (`editMap` con clave de fusión + `sealMerge` al soltar), el resaltado de la celda bajo el cursor, el cuentagotas (Ctrl+clic), `[` `]` para rotar, la paleta de miniaturas con `ImageButton` y los comandos de prueba (`ui map.dg …`). Modos (inspector → «Editar plano»): Suelo (8 tipos; «Sala nueva» pinta con una zona nueva y por tanto con muro hacia las demás), Borrar, Puerta (clic en el borde: cerrada → abierta → vano → secreta → nada; solo entre zonas distintas), Objeto (38 tiles de `Tiles/Dungeon/`, con rotación), Quitar objeto. Los muros no se dibujan a mano: salen solos entre suelo/vacío y entre zonas (`map/DungeonEdit.cpp`: `dungeonPaintFloor/EraseCell/FillFloor/CycleDoor/PlaceObj/Prune/Expand`). El lienzo dibuja desde una textura en memoria (`dungeonLiveSync`: se vuelve a componer al cambiar el hash del plano, con caché de los PNG de tiles) y el PNG de `assets/dungeons/` se reescribe al soltar el ratón. «Ampliar el plano» agrega casillas por cualquier lado y corre pins, fichas, trazos y niebla; «Descartar ediciones» regenera con la misma semilla y terreno. `gml --gen-dungeons` no pisa un plano retocado salvo con `--force`. 99 tests |
