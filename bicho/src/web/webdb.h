#pragma once
// web.db: la base del bicho web, armada con los volcados mensuales de Discogs (CC0), de una pasada cada uno:
//   masters  — cada disco (todas sus ediciones juntas) con artistas, año, géneros, estilos y videos de YouTube.
//   releases — cada edición: de la principal de cada master, el país, los sellos y el formato; de todas, sus
//              videos; y las que no tienen master (demos, singles, ediciones chicas) entran como discos propios.
//   artists  — la bio de cada artista y los integrantes de cada banda.
// Releases y artists son opcionales: sin ellos la base queda como con masters solo.
//
//   artists(id, name, dname, country, profile)   -- name: sin el "(3)" con que Discogs separa homónimos
//   albums(id, title, year, artist, genres, styles, country, labels, formats)  -- id < 0: un release sin master
//   album_artists(album_id, artist_id)
//   album_genres(genre, album_id), album_styles(style, album_id), album_labels(label, album_id)
//   videos(yt, album_id, title, duration, official)   -- official = 1: "Provided to YouTube by …"
//   artist_members(group_id, member_id, member)
#include <atomic>
#include <cstdint>
#include <functional>
#include <string>

struct WebDbInputs {
  std::string masters, releases, artists;  // los .xml.gz; masters hace falta, los otros no
};

struct WebDbStats {
  int64_t masters = 0, albums = 0, artists = 0, videos = 0, official = 0;
  int64_t releases = 0, single_releases = 0, main_releases = 0, profiles = 0, members = 0;
};

// Arma `db_path` desde cero (si existe, lo reemplaza). `progress`: qué volcado ("masters", "releases",
// "artists"; "index" al final, sin bytes), los bytes de su .gz leídos y el total.
bool webdb_build(const WebDbInputs& in, const std::string& db_path, const std::atomic<bool>* cancel,
                 const std::function<void(const char* stage, int64_t bytes, int64_t total, const WebDbStats&)>& progress,
                 WebDbStats* out, std::string* err);

// Lo que se le cuenta al LLM de la base: las tablas, qué tiene cada columna y cómo se usa.
const char* webdb_schema_for_llm();
