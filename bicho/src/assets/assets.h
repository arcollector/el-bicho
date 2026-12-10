#pragma once
#include <cstddef>

// Archivos metidos dentro del binario (fuentes, íconos, logo).
struct Asset {
  const char* name;           // nombre del archivo, sin carpeta: "DMSans-Regular.ttf"
  const unsigned char* data;
  std::size_t size;
};

// nullptr si no existe.
const Asset* asset_find(const char* name);
