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
  assets/gen/DMSans-12-400.ttf
  assets/gen/DMSans-12-500.ttf
  assets/gen/DMSans-14-400.ttf
  assets/gen/DMSans-14-700.ttf
  assets/gen/DMSans-16-400.ttf
  assets/gen/DMSans-16-700.ttf
  assets/gen/DMSans-18-700.ttf
  assets/fonts/SpaceMono-Regular.ttf
  assets/fonts/SpaceMono-Bold.ttf
  assets/gen/icons.ttf
  assets/cacert.pem
)
set(EMBED_DEPS "")
foreach(f ${EMBED_FILES})
  list(APPEND EMBED_DEPS "${CMAKE_SOURCE_DIR}/${f}")
endforeach()
string(REPLACE ";" "\\;" EMBED_FILES_ARG "${EMBED_FILES}")
set(EMBED_CPP "${CMAKE_BINARY_DIR}/assets_embed.cpp")
add_custom_command(
  OUTPUT "${EMBED_CPP}"
  COMMAND ${CMAKE_COMMAND} -DOUT=${EMBED_CPP} -DROOT=${CMAKE_SOURCE_DIR}
          "-DFILES=${EMBED_FILES_ARG}" -P ${CMAKE_SOURCE_DIR}/cmake/embed_run.cmake
  DEPENDS ${EMBED_DEPS} ${CMAKE_SOURCE_DIR}/cmake/embed_run.cmake
  COMMENT "Embebiendo assets")

# --- Núcleo (igual en XP y Linux) -------------------------------------------
add_library(bicho_core STATIC
  ${EMBED_CPP}
  src/ui/stb_impl.cpp
  src/ui/canvas.cpp
  src/ui/font.cpp
  src/ui/text.cpp
  src/ui/image.cpp
  src/ui/theme.cpp
  src/ui/ui.cpp
  src/ui/screens.cpp
  src/ui/rich_text.cpp
  src/ui/markup.cpp
  src/ui/textedit.cpp
  src/ui/conversation.cpp
  src/ui/demo.cpp
)
target_include_directories(bicho_core PUBLIC src third_party)

# --- Capa del sistema -------------------------------------------------------
if(WIN32)
  enable_language(RC)
  set(CMAKE_RC_FLAGS "${CMAKE_RC_FLAGS} -I${CMAKE_SOURCE_DIR}")
  target_sources(bicho_core PRIVATE src/os/win32/window_win32.cpp)
  target_link_libraries(bicho_core PUBLIC gdi32 user32 shell32)
  set(GUI_RC src/app/bicho.rc)
  # El .rc incluye el ícono: si cambia el .ico hay que recompilarlo.
  set_source_files_properties(src/app/bicho.rc PROPERTIES OBJECT_DEPENDS "${CMAKE_SOURCE_DIR}/assets/gen/bicho.ico")
else()
  find_package(X11 REQUIRED)
  target_sources(bicho_core PRIVATE src/os/posix/window_x11.cpp)
  target_include_directories(bicho_core PUBLIC ${X11_INCLUDE_DIR})
  target_link_libraries(bicho_core PUBLIC ${X11_LIBRARIES})
  set(GUI_RC "")
  # libstdc++ estático: el binario corre en distros con otra versión de g++.
  add_link_options(-static-libstdc++ -static-libgcc)
endif()

# --- HTTPS: mbedTLS 3.6 LTS compilado adentro ---------------------------------
set(ENABLE_PROGRAMS OFF CACHE BOOL "" FORCE)
set(ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(MBEDTLS_FATAL_WARNINGS OFF CACHE BOOL "" FORCE)
set(USE_SHARED_MBEDTLS_LIBRARY OFF CACHE BOOL "" FORCE)
set(USE_STATIC_MBEDTLS_LIBRARY ON CACHE BOOL "" FORCE)
set(GEN_FILES OFF CACHE BOOL "" FORCE)
set(MBEDTLS_USER_CONFIG_FILE "${CMAKE_SOURCE_DIR}/src/net/mbedtls_user_config.h" CACHE FILEPATH "" FORCE)
add_subdirectory(third_party/mbedtls EXCLUDE_FROM_ALL)

# Funciones que mbedTLS le pide al programa (aleatoriedad, fecha): van después de mbedcrypto
# en la línea de enlace, por eso en su propia librería.
add_library(bicho_tls_platform STATIC src/net/tls_platform.cpp)
target_link_libraries(bicho_tls_platform PRIVATE mbedcrypto)

add_library(bicho_net STATIC src/net/https.cpp)
target_include_directories(bicho_net PUBLIC src)
target_link_libraries(bicho_net PUBLIC mbedtls mbedx509 mbedcrypto bicho_tls_platform bicho_core)
if(WIN32)
  target_link_libraries(bicho_net PUBLIC ws2_32 advapi32)
endif()

# --- Programas ---------------------------------------------------------------
add_executable(bicho WIN32 src/app/main_gui.cpp ${GUI_RC})
target_link_libraries(bicho PRIVATE bicho_core)

add_executable(bicho-cli src/app/main_cli.cpp)
target_link_libraries(bicho-cli PRIVATE bicho_core bicho_net)
