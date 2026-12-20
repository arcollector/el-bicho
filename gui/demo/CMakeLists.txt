# gui-demo: el catálogo de los widgets (como un Storybook). Usa las fuentes y el tema del bicho. No va en los
# paquetes ni se arma con el resto: ./build.sh demo.
add_executable(gui-demo WIN32 EXCLUDE_FROM_ALL main.cpp)
target_compile_options(gui-demo PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(gui-demo PRIVATE bicho_core gui)
if(WIN32)
  target_link_options(gui-demo PRIVATE -static -static-libgcc -static-libstdc++)
endif()
