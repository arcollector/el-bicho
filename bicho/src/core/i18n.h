#pragma once
// Textos de la ventana en varios idiomas, como i18next: t("chat.new").
// Cada idioma es un JSON anidado ({"chat": {"new": "nuevo chat"}}) en la carpeta "idiomas" al lado del
// ejecutable: idiomas/es.json, idiomas/en.json. Se pueden editar, y un archivo nuevo (fr.json) es un
// idioma más; su nombre en Ajustes sale de la clave "_name". Si la carpeta no está, se usa la copia de
// es.json y en.json que va dentro del binario.
// Datos adentro con {{nombre}}: t("scan.not_found", {{"path", p}}).
// Plurales con _one / _other: t("band.tracks", n) busca "band.tracks_one" si n == 1 y si no
// "band.tracks_other", y pone el número (con el separador de miles del idioma) en {{count}}.
// Una clave que falta en el idioma elegido sale del español; si tampoco está, sale la clave misma.
// Las dos cosas quedan anotadas (i18n_missing) para las pruebas.
#include <cstdint>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

using I18nArgs = std::initializer_list<std::pair<const char*, std::string>>;

struct Language {
  std::string code;  // "es"
  std::string name;  // "español"
};

// Busca los idiomas (la carpeta idiomas/ en `dir`, más los de adentro) y elige uno: `code`, o si está
// vacío o no existe, el del sistema; si tampoco, inglés.
void i18n_init(const std::string& dir, const std::string& code);
void i18n_set(const std::string& code);  // cambia de idioma (tiene que estar en i18n_languages())
const std::string& i18n_lang();
const std::vector<Language>& i18n_languages();

std::string t(const char* key, I18nArgs args = {});
std::string t(const char* key, int64_t count, I18nArgs args = {});

// Números como se escriben en cada idioma ("_thousands" y "_decimal" del JSON): 2.450 / 2,450, 4,8 / 4.8.
std::string num(int64_t n);
std::string num1(double x);  // un decimal

// Para las pruebas.
const std::vector<std::string>& i18n_missing();  // "en:chat.new" (faltaba en inglés)
void i18n_clear_missing();
std::vector<std::string> i18n_keys(const std::string& code);  // todas las claves, aplanadas ("chat.new")
