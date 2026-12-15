#pragma once
// Discos que están en un servidor Subsonic / OpenSubsonic (Navidrome) y no en una carpeta. En el índice:
// albums.root = "subsonic:<url>"; albums.rel_path y tracks.rel_path, los ids del servidor. La clave no se
// guarda en la base: la registra la ventana (de bicho.ini) y se agrega al armar el link de cada tema.
#include <string>

bool is_remote_root(const std::string& root);
std::string remote_root(const std::string& url);      // "subsonic:http://localhost:4533"
std::string remote_url(const std::string& root);      // la URL sin "subsonic:"
void remote_set_key(const std::string& url, const std::string& key);
std::string remote_key(const std::string& url);
// El link para escuchar el tema `id`. `to_mp3`: que el servidor lo pase a MP3 de 320 (Winamp no toca FLAC
// por la red). Sin clave registrada para ese servidor, vacío.
std::string remote_stream_url(const std::string& root, const std::string& id, bool to_mp3);
// La tapa del disco `album_id` en el servidor, de `size` px (vacío sin clave).
std::string remote_cover_url(const std::string& root, const std::string& album_id, int size);
// De un link de remote_stream_url a "subsonic:<url>#<id>" (Library::track_key). Vacío si no es uno.
std::string remote_key_of_url(const std::string& link);
