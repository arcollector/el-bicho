# La versión del bicho: el número de commits (sube solo con cada commit) y cuándo se compiló.
# "+" si hay cambios sin commitear (sin contar third_party: el git de Linux ve como cambiados
# archivos con CRLF que el de Windows no). Se corre en cada compilación; los archivos se reescriben solo
# si cambian (así no se recompila nada si es el mismo minuto).
# Entra: ROOT (el repo), OUT_CPP, OUT_RC.
set(N 0)
execute_process(COMMAND git -c safe.directory=* -C "${ROOT}" rev-list --count HEAD
                OUTPUT_VARIABLE n RESULT_VARIABLE rc OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(rc EQUAL 0 AND n MATCHES "^[0-9]+$")
  set(N ${n})
endif()
set(PLUS "")
execute_process(COMMAND git -c safe.directory=* -c core.filemode=false -C "${ROOT}" status --porcelain --untracked-files=no
                        -- ":/" ":(top,exclude,glob)**/third_party/**"
                OUTPUT_VARIABLE dirty RESULT_VARIABLE rc ERROR_QUIET)
if(rc EQUAL 0 AND NOT dirty STREQUAL "")
  set(PLUS "+")
endif()
string(TIMESTAMP T "%Y-%m-%d %H:%M" UTC)

set(cpp "// Generado por cmake/version_run.cmake.\n#include \"core/version.h\"\n\nconst int kBichoBuild = ${N};\nconst char* const kBichoVersion = \"${N}${PLUS} (${T} UTC)\";\n")
set(rc "// Generado por cmake/version_run.cmake.\n#define BICHO_BUILD ${N}\n#define BICHO_VERSION_STR \"${N}${PLUS} (${T} UTC)\"\n")
foreach(pair "OUT_CPP;cpp" "OUT_RC;rc")
  list(GET pair 0 out)
  list(GET pair 1 var)
  set(old "")
  if(EXISTS "${${out}}")
    file(READ "${${out}}" old)
  endif()
  if(NOT old STREQUAL "${${var}}")
    file(WRITE "${${out}}" "${${var}}")
  endif()
endforeach()
