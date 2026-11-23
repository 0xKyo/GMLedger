# Ejecuta la app con un script de entrada simulada sobre una copia del proyecto de prueba y compara un archivo
# resultante con el esperado.
#
# Parámetros (-D): APP, SCRIPT, FIXTURE, WORK, CHECK (ruta relativa al proyecto), EXPECTED
# Requiere pantalla (en Linux sin escritorio: xvfb-run -a ctest -L ui).

foreach(var APP SCRIPT FIXTURE WORK CHECK EXPECTED)
  if(NOT DEFINED ${var})
    message(FATAL_ERROR "Falta el parámetro ${var}")
  endif()
endforeach()

file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
file(COPY "${FIXTURE}/" DESTINATION "${WORK}/proj")

if(NOT DEFINED NOTES)
  set(NOTES visual)  # modo de notas: visual (editor) · preview (lectura)
endif()

if(NOT DEFINED LANG)
  set(LANG es)  # los escenarios son deterministas: no dependen del idioma del sistema
endif()

execute_process(
  COMMAND "${APP}" --project "${WORK}/proj" --user-data "${WORK}/userdata" --theme oscuro --lang ${LANG} --reset-layout --notes ${NOTES}
          --script "${SCRIPT}"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
  TIMEOUT 90)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "La app terminó con '${rc}' (¿sin pantalla?).\n${out}\n${err}")
endif()

file(READ "${WORK}/proj/${CHECK}" actual)
file(READ "${EXPECTED}" expected)
string(REPLACE "\r\n" "\n" actual "${actual}")
string(REPLACE "\r\n" "\n" expected "${expected}")
if(NOT actual STREQUAL expected)
  file(WRITE "${WORK}/actual.md" "${actual}")
  message(FATAL_ERROR "El resultado no coincide con lo esperado.\n--- esperado (${EXPECTED})\n${expected}\n--- obtenido (${WORK}/actual.md)\n${actual}\n--- log\n${err}")
endif()
message(STATUS "OK: ${CHECK} coincide con ${EXPECTED}")
