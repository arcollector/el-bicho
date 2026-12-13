#pragma once
// bicho.ini: "[seccion]" y "clave = valor". Al guardar se conservan los comentarios, el orden y
// las claves que el programa no conoce (para que se pueda editar a mano sin miedo).
#include <string>
#include <vector>

class Ini {
 public:
  void parse(const std::string& text);
  std::string serialize() const;

  std::string get(const std::string& section, const std::string& key, const std::string& def = "") const;
  int get_int(const std::string& section, const std::string& key, int def) const;
  void set(const std::string& section, const std::string& key, const std::string& value);
  bool has(const std::string& section, const std::string& key) const;
  void remove(const std::string& section, const std::string& key);  // la línea entera
  void remove_section(const std::string& section);  // el encabezado y todo lo que tiene adentro

 private:
  struct Line {
    std::string section;  // a qué sección pertenece
    std::string key;      // vacío: comentario, línea en blanco o encabezado
    std::string value;
    std::string raw;      // la línea original (para lo que no es clave)
  };
  std::vector<Line> lines_;
};
