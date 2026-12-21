#pragma once
// web.db: la base del bicho web, armada de una pasada con el volcado de masters de Discogs (CC0).
// Cada disco con sus artistas, géneros y estilos, y los videos de YouTube que Discogs anotó para él.
//
//   artists(id, name, dname)             -- name: sin el "(3)" con que Discogs separa homónimos
//   albums(id, title, year, artist, genres, styles)   -- artist: el crédito como se muestra
//   album_artists(album_id, artist_id)
//   album_genres(genre, album_id), album_styles(style, album_id)
//   videos(yt, album_id, title, duration, official)   -- official = 1: "Provided to YouTube by …"
#include <atomic>
#include <cstdint>
#include <functional>
#include <string>

struct WebDbStats {
  int64_t masters = 0, albums = 0, artists = 0, videos = 0, official = 0;
};

// Arma `db_path` desde cero (si existe, lo reemplaza). `progress`: bytes del .gz leídos y el total.
bool webdb_build(const std::string& gz_path, const std::string& db_path, const std::atomic<bool>* cancel,
                 const std::function<void(int64_t bytes, int64_t total, const WebDbStats&)>& progress,
                 WebDbStats* out, std::string* err);

// Lo que se le cuenta al LLM de la base: las tablas, qué tiene cada columna y cómo se usa.
const char* webdb_schema_for_llm();
