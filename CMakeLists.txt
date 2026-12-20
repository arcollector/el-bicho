# Monorepo: cada carpeta es un proyecto.
#   gui/    los widgets (gui.dll / libgui.so), sin nada del bicho: se reusa en otros programas
#   bicho/  BiCHO
# Todo lo compilado (.exe, .dll, .so) queda junto en la carpeta de compilación (out/xp, out/linux...),
# así cada programa encuentra sus DLL al lado.
cmake_minimum_required(VERSION 3.16)
project(monorepo C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

# Los intermedios de cada proyecto van en _gui y _bicho (en Linux el programa ya se llama "bicho").
add_subdirectory(gui _gui)
add_subdirectory(bicho _bicho)
add_subdirectory(gui/demo _gui_demo)
