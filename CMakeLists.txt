cmake_minimum_required(VERSION 3.25)
project(GMLedger VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(CM_BUILD_TESTS "Compilar los tests" ON)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(Dependencies)

find_package(OpenGL REQUIRED)
find_package(Threads REQUIRED)

# ----------------------------------------------------------------------------- núcleo (sin UI)
add_library(GMLCore STATIC
  src/util/Log.cpp
  src/util/Paths.cpp
  src/util/Text.cpp
  src/doc/Document.cpp
  src/doc/RangeOps.cpp
  src/doc/Inline.cpp
  src/i18n/I18n.cpp
  src/i18n/Strings.cpp
  src/app/Settings.cpp
  src/store/Yaml.cpp
  src/store/EntityFile.cpp
  src/store/Store.cpp
  src/index/Index.cpp
  src/core/Entity.cpp
  src/core/Command.cpp
  src/core/Commands.cpp
  src/core/Project.cpp
  src/core/FieldDefs.cpp
  src/core/NpcGen.cpp
  src/map/MapDoc.cpp
  src/map/HexMap.cpp
  src/map/Dungeon.cpp
  src/map/DungeonEdit.cpp
  src/party/Encounter.cpp
  src/tools/Markdown.cpp
  src/tools/Exporter.cpp
)
target_include_directories(GMLCore PUBLIC src)
target_link_libraries(GMLCore PUBLIC SDL3::SDL3 nlohmann_json::nlohmann_json stb Threads::Threads)
if(WIN32)
  target_link_libraries(GMLCore PUBLIC dbghelp)  # pila del hilo principal en el perro guardián (util/Log.cpp)
endif()

# ----------------------------------------------------------------------------- aplicación
include(EmbedFile)
set(CM_FONT_SRC "${CMAKE_BINARY_DIR}/generated/font_roboto.cpp")
if(NOT EXISTS "${CM_FONT_SRC}")
  embed_file("${imgui_SOURCE_DIR}/misc/fonts/Roboto-Medium.ttf" "${CM_FONT_SRC}" g_fontRoboto)
endif()
set(CM_MONO_SRC "${CMAKE_BINARY_DIR}/generated/font_cousine.cpp")
if(NOT EXISTS "${CM_MONO_SRC}")
  embed_file("${imgui_SOURCE_DIR}/misc/fonts/Cousine-Regular.ttf" "${CM_MONO_SRC}" g_fontCousine)
endif()

# Roboto en negrita/cursiva (Apache 2.0): res/fonts/
set(CM_FACE_SRCS "")
foreach(face "Bold:Roboto-Bold" "Italic:Roboto-MediumItalic" "BoldItalic:Roboto-BoldItalic")
  string(REPLACE ":" ";" face_parts "${face}")
  list(GET face_parts 0 face_sym)
  list(GET face_parts 1 face_file)
  set(face_cpp "${CMAKE_BINARY_DIR}/generated/font_${face_file}.cpp")
  if(NOT EXISTS "${face_cpp}")
    embed_file("${CMAKE_CURRENT_SOURCE_DIR}/res/fonts/${face_file}.ttf" "${face_cpp}" g_fontRoboto${face_sym})
  endif()
  list(APPEND CM_FACE_SRCS "${face_cpp}")
endforeach()

add_executable(gml
  src/main.cpp
  ${CM_FACE_SRCS}
  src/app/App.cpp
  src/ui/ImageCache.cpp
  src/ui/HexTiles.cpp
  src/ui/DungeonRender.cpp
  src/ui/DungeonBatch.cpp
  src/ui/RichEdit.cpp
  src/ui/Theme.cpp
  src/ui/MarkdownView.cpp
  src/ui/Workspace.cpp
  src/ui/WorkspaceEntities.cpp
  src/ui/WorkspaceMap.cpp
  src/ui/WorkspaceParty.cpp
  src/ui/WorkspaceNpcGen.cpp
  src/ui/WorkspaceDungeon.cpp
  src/ui/WorkspaceGraph.cpp
  ${CM_FONT_SRC}
  ${CM_MONO_SRC}
  src/ui/WorkspaceRichText.cpp
)
target_link_libraries(gml PRIVATE GMLCore imgui OpenGL::GL)
target_compile_definitions(gml PRIVATE CM_VERSION="${PROJECT_VERSION}")

# ----------------------------------------------------------------------------- flags
foreach(tgt GMLCore gml)
  if(MSVC)
    target_compile_options(${tgt} PRIVATE /W4 /utf-8 /permissive-)
  else()
    target_compile_options(${tgt} PRIVATE -Wall -Wextra -Wpedantic)
  endif()
endforeach()

if(MSVC)
  # Manifest: code page UTF-8 + DPI awareness (rutas y argumentos en UTF-8)
  target_sources(gml PRIVATE res/app.manifest)
  # Release sin consola; Debug conserva consola para ver logs
  set_target_properties(gml PROPERTIES WIN32_EXECUTABLE $<NOT:$<CONFIG:Debug>>)
  target_link_options(gml PRIVATE $<$<NOT:$<CONFIG:Debug>>:/ENTRY:mainCRTStartup>)
endif()

# Carpeta de salida común para ejecutar sin instalar
set_target_properties(gml PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
  RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_BINARY_DIR}/bin"
  RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/bin"
  RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO "${CMAKE_BINARY_DIR}/bin"
)

# ----------------------------------------------------------------------------- empaquetado (zip portable)
install(TARGETS gml RUNTIME DESTINATION .)
install(FILES README.md DESTINATION .)
set(CPACK_GENERATOR ZIP)
set(CPACK_PACKAGE_NAME "GMLedger")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_FILE_NAME "GMLedger-${PROJECT_VERSION}-${CMAKE_SYSTEM_NAME}")
set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY ON)
include(CPack)

# ----------------------------------------------------------------------------- tests
if(CM_BUILD_TESTS)
  enable_testing()
  file(GLOB CM_TEST_SOURCES CONFIGURE_DEPENDS tests/*.cpp)
  add_executable(GMLTests ${CM_TEST_SOURCES})
  target_link_libraries(GMLTests PRIVATE GMLCore doctest::doctest)
  # Raíz del mundo existente (para el test del importador): GM Ledger/Data = carpeta del mundo existente
  get_filename_component(CM_WORLD_DIR "${CMAKE_CURRENT_SOURCE_DIR}/data" ABSOLUTE)
  target_compile_definitions(GMLTests PRIVATE CM_WORLD_DIR="${CM_WORLD_DIR}" CM_SRC_DIR="${CMAKE_CURRENT_SOURCE_DIR}/src")
  if(MSVC)
    target_compile_options(GMLTests PRIVATE /W4 /utf-8 /permissive-)
  endif()
  set_target_properties(GMLTests PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_BINARY_DIR}/bin" RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/bin")
  add_test(NAME GMLTests COMMAND GMLTests)
  set_tests_properties(GMLTests PROPERTIES LABELS unit)

  # Tests de interfaz: abren la ventana y simulan teclado/ratón (necesitan pantalla; en Linux: xvfb-run -a ctest -L ui)
  option(CM_UI_TESTS "Registrar los tests de interfaz (label 'ui')" OFF)
  if(CM_UI_TESTS)
    file(GLOB CM_UI_SCRIPTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/ui/*.script")
    foreach(script ${CM_UI_SCRIPTS})
      get_filename_component(scenario "${script}" NAME_WE)
      set(scenario_lang es)
      if(scenario MATCHES "_en$")  # escenarios *_en se ejecutan con la interfaz en inglés
        set(scenario_lang en)
      endif()
      set(scenario_notes visual)
      if(scenario MATCHES "^read_")  # escenarios read_* usan la vista de Lectura
        set(scenario_notes preview)
      endif()
      add_test(NAME ui_${scenario}
        COMMAND ${CMAKE_COMMAND}
          -DAPP=$<TARGET_FILE:gml>
          -DLANG=${scenario_lang}
          -DNOTES=${scenario_notes}
          -DSCRIPT=${script}
          -DFIXTURE=${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/mini
          -DWORK=${CMAKE_BINARY_DIR}/uitest/${scenario}
          -DCHECK=npcs/ana.md
          -DEXPECTED=${CMAKE_CURRENT_SOURCE_DIR}/tests/ui/${scenario}.expected.md
          -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/ui/run_ui_test.cmake)
      set_tests_properties(ui_${scenario} PROPERTIES LABELS ui TIMEOUT 120 RUN_SERIAL TRUE)
    endforeach()
  endif()
endif()
