# BiCHO. Se compila desde la raíz del monorepo (usa la librería gui de ../gui).
cmake_minimum_required(VERSION 3.16)
project(bicho C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

add_compile_options(-Wall -Wextra -Wno-unused-parameter)
if(CMAKE_BUILD_TYPE STREQUAL "Release")
  add_link_options(-s)
endif()

# --- Assets embebidos -------------------------------------------------------
set(EMBED_FILES
  assets/gen/Nunito-400.ttf
  assets/gen/Nunito-600.ttf
  assets/gen/Nunito-800.ttf
  assets/fonts/IBMPlexMono-Regular.ttf
  assets/fonts/IBMPlexMono-Medium.ttf
  assets/gen/icons.ttf
  assets/gen/icons-600.ttf
  assets/gen/icons-700.ttf
  assets/gen/bicho-64.png
  assets/gen/bicho-baila.png
  assets/gen/no-cover.jpg
  assets/cacert.pem
  assets/i18n/es.json
  assets/i18n/en.json
)
set(EMBED_DEPS "")
foreach(f ${EMBED_FILES})
  list(APPEND EMBED_DEPS "${PROJECT_SOURCE_DIR}/${f}")
endforeach()
string(REPLACE ";" "\\;" EMBED_FILES_ARG "${EMBED_FILES}")
set(EMBED_CPP "${CMAKE_CURRENT_BINARY_DIR}/assets_embed.cpp")
add_custom_command(
  OUTPUT "${EMBED_CPP}"
  COMMAND ${CMAKE_COMMAND} -DOUT=${EMBED_CPP} -DROOT=${PROJECT_SOURCE_DIR}
          "-DFILES=${EMBED_FILES_ARG}" -P ${PROJECT_SOURCE_DIR}/cmake/embed_run.cmake
  DEPENDS ${EMBED_DEPS} ${PROJECT_SOURCE_DIR}/cmake/embed_run.cmake
  COMMENT "Embebiendo assets")

# La versión, en cada compilación (cmake/version_run.cmake).
set(VERSION_CPP "${CMAKE_CURRENT_BINARY_DIR}/version.cpp")
set(VERSION_RC_H "${CMAKE_CURRENT_BINARY_DIR}/version_rc.h")
add_custom_target(bicho_version
  COMMAND ${CMAKE_COMMAND} -DROOT=${PROJECT_SOURCE_DIR} -DOUT_CPP=${VERSION_CPP} -DOUT_RC=${VERSION_RC_H}
          -P ${PROJECT_SOURCE_DIR}/cmake/version_run.cmake
  BYPRODUCTS "${VERSION_CPP}" "${VERSION_RC_H}"
  COMMENT "Versión")

# --- Núcleo (igual en XP y Linux) -------------------------------------------
add_library(bicho_core STATIC
  ${EMBED_CPP}
  ${VERSION_CPP}
  src/ui/theme.cpp
  src/ui/ui.cpp
  src/ui/screens.cpp
  src/ui/markup.cpp
  src/ui/conversation.cpp
  src/ui/fields.cpp
  src/core/strutil.cpp
  src/core/ini.cpp
  src/core/config.cpp
  src/core/json.cpp
  src/core/i18n.cpp
  src/os/mic_common.cpp
)
target_include_directories(bicho_core PUBLIC src third_party)
target_link_libraries(bicho_core PUBLIC gui)
add_dependencies(bicho_core bicho_version)

# --- Capa del sistema -------------------------------------------------------
if(WIN32)
  enable_language(RC)
  set(CMAKE_RC_FLAGS "${CMAKE_RC_FLAGS} -I${PROJECT_SOURCE_DIR} -I${CMAKE_CURRENT_BINARY_DIR}")
  target_sources(bicho_core PRIVATE src/os/win32/fs_win32.cpp src/os/win32/process_win32.cpp src/os/win32/mic_win32.cpp)
  target_link_libraries(bicho_core PUBLIC gdi32 user32 shell32 advapi32)
  set(GUI_RC src/app/bicho.rc)
  # El .rc incluye el ícono: si cambia el .ico hay que recompilarlo.
  set_source_files_properties(src/app/bicho.rc PROPERTIES OBJECT_DEPENDS "${PROJECT_SOURCE_DIR}/assets/gen/bicho.ico;${VERSION_RC_H}")
else()
  target_sources(bicho_core PRIVATE src/os/posix/fs_posix.cpp src/os/posix/process_posix.cpp src/os/posix/mic_posix.cpp)
  target_link_libraries(bicho_core PUBLIC ${CMAKE_DL_LIBS})
  set(GUI_RC "")
  # La libstdc++ del sistema, la misma que usa libgui.so (con una copia en cada uno se rompe). Los
  # paquetes para entregar se compilan en CentOS 7: lo que piden lo tiene cualquier Linux desde 2014.
  # libX11 no se enlaza: la carga gui al abrir la ventana.
  add_link_options(-Wl,--as-needed)
endif()

# --- HTTPS: mbedTLS 3.6 LTS compilado adentro ---------------------------------
set(ENABLE_PROGRAMS OFF CACHE BOOL "" FORCE)
set(ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(MBEDTLS_FATAL_WARNINGS OFF CACHE BOOL "" FORCE)
set(USE_SHARED_MBEDTLS_LIBRARY OFF CACHE BOOL "" FORCE)
set(USE_STATIC_MBEDTLS_LIBRARY ON CACHE BOOL "" FORCE)
set(GEN_FILES OFF CACHE BOOL "" FORCE)
set(MBEDTLS_USER_CONFIG_FILE "${PROJECT_SOURCE_DIR}/src/net/mbedtls_user_config.h" CACHE FILEPATH "" FORCE)
add_subdirectory(third_party/mbedtls EXCLUDE_FROM_ALL)

# Funciones que mbedTLS le pide al programa (aleatoriedad, fecha): van después de mbedcrypto
# en la línea de enlace, por eso en su propia librería.
add_library(bicho_tls_platform STATIC src/net/tls_platform.cpp)
target_link_libraries(bicho_tls_platform PRIVATE mbedcrypto)

add_library(bicho_net STATIC src/net/https.cpp src/net/license.cpp)
target_include_directories(bicho_net PUBLIC src)
target_link_libraries(bicho_net PUBLIC mbedtls mbedx509 mbedcrypto bicho_tls_platform bicho_core)
if(WIN32)
  target_link_libraries(bicho_net PUBLIC ws2_32 advapi32)
endif()

# --- Índice: SQLite (amalgamation, dominio público) ---------------------------
# Va afuera del programa: sqlite3.dll en Windows, libsqlite3.so en Linux, al lado de los
# ejecutables (que la buscan en su propia carpeta).
add_library(sqlite3 SHARED third_party/sqlite/sqlite3.c)
if(WIN32)
  # "sqlite3.dll" y no "libsqlite3.dll"; sin depender de libgcc_s.
  set_target_properties(sqlite3 PROPERTIES PREFIX "")
  target_link_options(sqlite3 PRIVATE -static -static-libgcc)
else()
  # Solo $ORIGIN (la carpeta del ejecutable), sin la ruta absoluta de compilación.
  set(CMAKE_BUILD_WITH_INSTALL_RPATH ON)
  set(CMAKE_INSTALL_RPATH "$ORIGIN")
endif()
target_include_directories(sqlite3 PUBLIC third_party/sqlite)
target_compile_definitions(sqlite3 PUBLIC
  SQLITE_THREADSAFE=1           # el escáner escribe desde otro hilo
  SQLITE_DEFAULT_FOREIGN_KEYS=1
  SQLITE_DQS=0
  SQLITE_OMIT_LOAD_EXTENSION
  SQLITE_OMIT_DEPRECATED
  SQLITE_ENABLE_FTS5            # búsqueda de texto (fase 4)
  SQLITE_DEFAULT_WAL_SYNCHRONOUS=1)
target_compile_options(sqlite3 PRIVATE -w)
if(WIN32)
  target_compile_options(sqlite3 PRIVATE -include "${PROJECT_SOURCE_DIR}/src/scan/sqlite_xp.h")
  # Windows 98 ignores OVERLAPPED offsets on disk files: seek, then read (see sqlite_xp.h).
  target_compile_definitions(sqlite3 PRIVATE SQLITE_WIN32_NO_OVERLAPPED)
endif()
if(NOT WIN32)
  find_package(Threads REQUIRED)
  target_link_libraries(sqlite3 PUBLIC Threads::Threads ${CMAKE_DL_LIBS} m)
endif()

# --- Tags: TagLib 2.3 (usada bajo la licencia MPL 1.1, ver plan.md) -------------
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(BUILD_BINDINGS OFF CACHE BOOL "" FORCE)
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(WITH_ZLIB OFF CACHE BOOL "" FORCE)
set(WITH_MATROSKA OFF CACHE BOOL "" FORCE)
set(WITH_MOD OFF CACHE BOOL "" FORCE)
set(WITH_SHORTEN OFF CACHE BOOL "" FORCE)
set(WITH_TRUEAUDIO OFF CACHE BOOL "" FORCE)
set(WITH_DSF OFF CACHE BOOL "" FORCE)
add_subdirectory(third_party/taglib EXCLUDE_FROM_ALL)
target_compile_options(tag PRIVATE -w)
# TagLib solo publica sus headers al instalarla: para usarla desde el árbol se agregan a mano.
file(GLOB TAGLIB_DIRS LIST_DIRECTORIES true "${PROJECT_SOURCE_DIR}/third_party/taglib/taglib/*")
list(FILTER TAGLIB_DIRS EXCLUDE REGEX "[.][a-z]+$")
add_library(taglib_bicho INTERFACE)
target_link_libraries(taglib_bicho INTERFACE tag)
target_include_directories(taglib_bicho INTERFACE
  "${PROJECT_SOURCE_DIR}/third_party/taglib/taglib" ${TAGLIB_DIRS} "${CMAKE_CURRENT_BINARY_DIR}/third_party/taglib")

# --- zlib 1.3.1 (licencia zlib): solo lo de descomprimir, para los volcados .gz de Discogs ---
add_library(zlib_inflate STATIC
  third_party/zlib/adler32.c third_party/zlib/crc32.c third_party/zlib/inffast.c
  third_party/zlib/inflate.c third_party/zlib/inftrees.c third_party/zlib/zutil.c)
target_include_directories(zlib_inflate PUBLIC third_party/zlib)
target_compile_options(zlib_inflate PRIVATE -w)

# --- Escáner e índice ---------------------------------------------------------
add_library(bicho_scan STATIC
  src/scan/discogs.cpp
  src/scan/db.cpp
  src/scan/foldername.cpp
  src/scan/nfo.cpp
  src/scan/tags.cpp
  src/scan/walk.cpp
  src/scan/scanner.cpp
  src/scan/sample.cpp
  src/scan/library.cpp
  src/scan/search.cpp
  src/scan/cover.cpp
  src/scan/remote.cpp
  src/scan/subsonic.cpp
  src/scan/lyrics.cpp
)
target_link_libraries(bicho_scan PUBLIC bicho_core bicho_net sqlite3 taglib_bicho zlib_inflate)

# --- Reproductor (Winamp / Audacious) y búsqueda directa ------------------------
add_library(bicho_play STATIC
  src/play/playlist.cpp
  src/play/audacious.cpp
  src/play/monitor.cpp
  src/play/dj.cpp
  src/play/jellyfin.cpp
)
if(WIN32)
  target_sources(bicho_play PRIVATE src/play/winamp_win32.cpp)
endif()
target_link_libraries(bicho_play PUBLIC bicho_scan bicho_net)

# --- El cerebro: cliente de LLM, pedido → lista, y chats guardados ----------------
add_library(bicho_llm STATIC
  src/llm/voice.cpp
  src/llm/client.cpp
  src/llm/brain.cpp
  src/llm/chats.cpp
  src/llm/tagger.cpp
)
target_link_libraries(bicho_llm PUBLIC bicho_play bicho_net)

# --- Programas ---------------------------------------------------------------
add_executable(bicho WIN32 src/app/main_gui.cpp ${GUI_RC})
target_link_libraries(bicho PRIVATE bicho_core bicho_scan bicho_play bicho_llm)
# Friends & family (./build.sh dist-ff): sin serial, con marca de agua, y deja de andar en esa fecha
# (segundos desde 1970). Vacío: el bicho de siempre.
set(BICHO_FF_UNTIL "" CACHE STRING "friends & family: vence en esta fecha (segundos desde 1970)")
if(BICHO_FF_UNTIL)
  target_compile_definitions(bicho PRIVATE BICHO_FF_UNTIL=${BICHO_FF_UNTIL}LL)
endif()
# Los idiomas van también sueltos al lado del ejecutable (lang/es.json...): se pueden editar sin compilar.
add_custom_command(TARGET bicho POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${PROJECT_SOURCE_DIR}/assets/i18n $<TARGET_FILE_DIR:bicho>/lang)

# Firma los seriales: solo en tu máquina (no va en los paquetes ni se arma con el resto).
# La aleatoriedad (tls_platform.cpp) va como fuente: como librería quedaría antes de mbedcrypto.
add_executable(bicho-keygen EXCLUDE_FROM_ALL src/app/main_keygen.cpp src/net/tls_platform.cpp)
target_link_libraries(bicho-keygen PRIVATE bicho_net)

# Los datos de muestra (los chats del mock): para render-mock, las pruebas y bicho-demo. No van en el bicho
# que se entrega: ni sus textos quedan adentro.
add_library(bicho_demo STATIC src/ui/demo.cpp)
target_link_libraries(bicho_demo PUBLIC bicho_core)

# El mismo bicho con "--demo" (los chats del mock en memoria): solo para las pruebas, no se entrega.
add_executable(bicho-demo WIN32 src/app/main_gui.cpp ${GUI_RC})
target_compile_definitions(bicho-demo PRIVATE BICHO_DEMO)
target_link_libraries(bicho-demo PRIVATE bicho_demo bicho_core bicho_scan bicho_play bicho_llm)

add_executable(bicho-cli src/app/main_cli.cpp)
target_link_libraries(bicho-cli PRIVATE bicho_demo bicho_core bicho_scan bicho_play bicho_llm)

# Windows 98: replacements for functions the runtime and third-party code import but 98 lacks or ignores
# (gui/src/win9x_shims.cpp, src/os/win32/win9x_net_shims.cpp). They go straight into each .exe.
if(WIN32)
  foreach(exe bicho bicho-demo bicho-cli)
    target_sources(${exe} PRIVATE ${PROJECT_SOURCE_DIR}/../gui/src/win9x_shims.cpp src/os/win32/win9x_net_shims.cpp)
  endforeach()
endif()

# bicho-web: el server de la web (pedido → lista de YouTube). Solo Linux (va en el VPS), y aparte.
if(NOT WIN32)
  add_executable(bicho-web EXCLUDE_FROM_ALL src/web/main_web.cpp src/web/webdb.cpp src/web/agent.cpp)
  target_link_libraries(bicho-web PRIVATE bicho_core bicho_scan bicho_llm mbedcrypto pthread)
endif()
