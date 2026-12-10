#pragma once
// Discogs: el volcado mensual de "masters" (data.discogs.com, CC0) leído de una sola pasada, sin
// internet. De cada disco se guarda, para las bandas de la colección que se llaman igual, el año,
// el título, los géneros y los estilos (Goregrind, Grindcore, Crust...). El LLM etiqueta con eso.
//
// El archivo es el .xml.gz tal como se baja (~600 MB): se descomprime de a pedazos, nunca entero.
#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "scan/db.h"

// Un <master> del volcado.
struct DiscogsMaster {
  std::vector<std::string> artists;  // los nombres de los artistas, tal cual ("Inhumation (3)")
  std::string credit;                // el crédito entero con sus uniones ("X & Y"), si hay más de uno
  int year = 0;
  std::string title;
  std::vector<std::string> genres, styles;
};
// Lee un <master>…</master>. false si no tiene artistas.
bool discogs_parse_master(std::string_view xml, DiscogsMaster& m);
// "Inhumation (3)" → "Inhumation": Discogs numera así a los artistas con el mismo nombre.
std::string discogs_base_name(const std::string& name);

// Lo que se le pasa al LLM de una banda: los artistas de Discogs con ese nombre, uno por línea.
// "Flesh Grinder: 9 discos 1995-2004 · estilos: Goregrind 9, Grindcore 7 · géneros: Rock 9 · ej.: ..."
// Los títulos que coinciden con los discos del usuario van primero.
std::vector<std::string> discogs_lines(const std::vector<DiscogsRow>& rows, const std::vector<std::string>& albums);

struct DiscogsProgress {
  int64_t bytes = 0, total = 0;  // del .gz
  int64_t masters = 0, matched = 0;
  int bands = 0;                 // las que se buscan en esta pasada
  int percent() const { return total ? (int)(bytes * 100 / total) : 0; }
};

// Busca en el volcado las bandas de bicho.db (con `only_new`, solo las que todavía no se buscaron)
// y guarda lo que encuentra. Si se cortó no guarda nada.
bool discogs_import(const std::string& gz_path, Db& db, bool only_new, const std::atomic<bool>* cancel,
                    const std::function<void(const DiscogsProgress&)>& progress, DiscogsProgress* out,
                    std::string* err);

// El volcado guardado en el índice, o uno con nombre de masters al lado del programa o de bicho.db.
std::string discogs_find_dump(Db& db, const std::string& db_path);
