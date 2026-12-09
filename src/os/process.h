#pragma once
// Lanzar programas externos (el reproductor) sin esperar, o esperar y leer lo que escriben.
#include <string>
#include <vector>

// Arranca `exe` con `args` y vuelve enseguida. No hereda la consola ni los handles.
bool spawn_process(const std::string& exe, const std::vector<std::string>& args, std::string* err = nullptr);
// Corre y espera hasta `timeout_ms`; devuelve false si no arrancó, tardó demasiado o salió con error.
bool run_capture(const std::string& exe, const std::vector<std::string>& args, std::string& out, int timeout_ms = 2000);
