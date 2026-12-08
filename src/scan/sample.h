#pragma once
// Colección de muestra para los tests del escáner: MP3 con ID3v2 y FLAC con Vorbis comments,
// de pocos KB cada uno, con los casos difíciles (escena, CD1/CD2, .nfo en cp437, acentos, roto).
#include <string>

bool make_sample_collection(const std::string& dir, std::string* err);
