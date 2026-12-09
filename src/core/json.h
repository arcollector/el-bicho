#pragma once
// JSON mínimo para hablar con los LLM: armar pedidos y leer respuestas. Números como double,
// objetos con el orden de inserción (los prompts quedan legibles).
#include <string>
#include <utility>
#include <vector>

class Json {
 public:
  enum Type { Null, Bool, Number, String, Array, Object };

  Json() = default;
  Json(bool b) : type_(Bool), b_(b) {}
  Json(int n) : type_(Number), n_(n) {}
  Json(double n) : type_(Number), n_(n) {}
  Json(const char* s) : type_(String), s_(s) {}
  Json(const std::string& s) : type_(String), s_(s) {}
  static Json array() { Json j; j.type_ = Array; return j; }
  static Json object() { Json j; j.type_ = Object; return j; }

  Type type() const { return type_; }
  bool is_null() const { return type_ == Null; }
  bool is_string() const { return type_ == String; }
  bool is_array() const { return type_ == Array; }
  bool is_object() const { return type_ == Object; }

  // Lectura tolerante: lo que no es del tipo pedido da el valor por defecto.
  std::string str(const std::string& def = "") const;
  double num(double def = 0) const;
  int integer(int def = 0) const { return (int)num(def); }
  bool boolean(bool def = false) const;
  size_t size() const { return type_ == Array ? arr_.size() : type_ == Object ? obj_.size() : 0; }
  const Json& operator[](size_t i) const;
  const Json& operator[](int i) const { return (*this)[(size_t)(i < 0 ? 0 : i)]; }
  const Json& operator[](const std::string& key) const;  // Null si no está
  const Json& operator[](const char* key) const { return (*this)[std::string(key)]; }
  bool has(const std::string& key) const;
  const std::vector<std::pair<std::string, Json>>& items() const { return obj_; }

  // Escritura.
  Json& push(Json v);
  Json& set(const std::string& key, Json v);  // reemplaza si ya está

  std::string dump() const;

  // Parser estricto. `err` dice dónde falló.
  static bool parse(const std::string& text, Json& out, std::string* err = nullptr);
  // Para respuestas de LLM: saca ```json ... ```, texto antes y después, y prueba con el primer
  // objeto {...} balanceado que parsee.
  static bool parse_loose(const std::string& text, Json& out);

 private:
  Type type_ = Null;
  bool b_ = false;
  double n_ = 0;
  std::string s_;
  std::vector<Json> arr_;
  std::vector<std::pair<std::string, Json>> obj_;
  friend struct JsonParser;
};

std::string json_escape(const std::string& s);  // con comillas
