// bicho-keygen: crea la clave para firmar seriales y firma tandas. Corre solo en tu máquina; no va en
// los paquetes. La carpeta de la clave va fuera del repo, con backup: sin ella no se pueden hacer más
// seriales que el bicho acepte.
//
//   bicho-keygen new CARPETA          crea CARPETA/privada.txt y dice la clave pública (va en license.cpp)
//   bicho-keygen make CARPETA N       N seriales nuevos, uno por línea (para pegar en itch.io); quedan
//                                     anotados en CARPETA/emitidos.txt con su número
#include <cstdio>
#include <cstdlib>
#include <string>

#include "net/license.h"

namespace {

bool read_all(const std::string& path, std::string& out) {
  FILE* f = std::fopen(path.c_str(), "rb");
  if (!f) return false;
  char buf[4096];
  size_t n;
  while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
  std::fclose(f);
  return true;
}

std::string trim(std::string s) {
  while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) s.pop_back();
  return s;
}

int usage() {
  std::fprintf(stderr,
               "bicho-keygen new CARPETA      la clave nueva (en CARPETA/privada.txt)\n"
               "bicho-keygen make CARPETA N   N seriales nuevos (anotados en CARPETA/emitidos.txt)\n");
  return 2;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) return usage();
  std::string cmd = argv[1], dir = argv[2];
  std::string priv_path = dir + "/privada.txt", log_path = dir + "/emitidos.txt";
  if (cmd == "new" && argc == 3) {
    std::string old;
    if (read_all(priv_path, old)) {
      std::fprintf(stderr, "ya hay una clave en %s: no la piso\n", priv_path.c_str());
      return 1;
    }
    std::string priv, pub;
    if (!serial_new_key(&priv, &pub)) {
      std::fprintf(stderr, "no se pudo crear la clave\n");
      return 1;
    }
    FILE* f = std::fopen(priv_path.c_str(), "wb");
    if (!f) {
      std::fprintf(stderr, "no se puede escribir %s\n", priv_path.c_str());
      return 1;
    }
    std::fprintf(f, "%s\n", priv.c_str());
    std::fclose(f);
    std::printf("%s\n", pub.c_str());
    return 0;
  }
  if (cmd == "make" && argc == 4) {
    int count = std::atoi(argv[3]);
    std::string priv;
    if (count <= 0 || count > 100000) return usage();
    if (!read_all(priv_path, priv)) {
      std::fprintf(stderr, "no está la clave en %s\n", priv_path.c_str());
      return 1;
    }
    priv = trim(priv);
    // El próximo número: uno más que el último anotado.
    std::string log;
    read_all(log_path, log);
    unsigned long last = 0;
    size_t at = 0;
    while (at < log.size()) {
      size_t end = log.find('\n', at);
      if (end == std::string::npos) end = log.size();
      unsigned long n = std::strtoul(log.substr(at, end - at).c_str(), nullptr, 10);
      if (n > last) last = n;
      at = end + 1;
    }
    FILE* f = std::fopen(log_path.c_str(), "ab");
    if (!f) {
      std::fprintf(stderr, "no se puede escribir %s\n", log_path.c_str());
      return 1;
    }
    for (int i = 0; i < count; ++i) {
      unsigned long n = last + 1 + i;
      std::string s = serial_make(priv, (uint32_t)n);
      if (s.empty() || serial_check(s) != SerialCheck::Ok) {
        std::fprintf(stderr, "falló el serial %lu (¿la clave pública de license.cpp es de esta privada?)\n", n);
        std::fclose(f);
        return 1;
      }
      std::fprintf(f, "%lu %s\n", n, s.c_str());
      std::printf("%s\n", s.c_str());
    }
    std::fclose(f);
    return 0;
  }
  return usage();
}
