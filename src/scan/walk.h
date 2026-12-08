#pragma once
// Primera pasada del escaneo: recorrer carpetas y juntar las que son discos, sin abrir archivos.
#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

struct AlbumDir {
  std::string path;                  // la carpeta del disco
  std::vector<std::string> discs;    // subcarpetas CD1, CD2... que se juntan en este disco
  int64_t mtime = 0;                 // la más nueva entre la carpeta, sus discos y sus archivos
};

struct WalkError {
  std::string path, reason;
};

// ¿"CD1", "CD 2", "Disc_3", "disco 1", "DVD1"? Esas subcarpetas son parte del disco de arriba.
bool is_disc_subfolder(const std::string& name);
// Carpetas que no se recorren: las del sistema, papelera, symlinks (para no dar vueltas en círculo).
bool skip_folder(const std::string& parent_path, const std::string& name);

struct WalkCallbacks {
  std::function<void(const AlbumDir&)> album;          // se encontró un disco
  std::function<void(const WalkError&)> error;         // no se pudo leer una carpeta
  std::function<void(const std::string&)> visiting;    // carpeta actual (para mostrar)
};

// Recorre `root` en profundidad. Para si `cancel` se pone en true. Devuelve false si se canceló.
bool walk_albums(const std::string& root, const WalkCallbacks& cb, const std::atomic<bool>& cancel);
