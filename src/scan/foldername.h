#pragma once
// Datos de un disco a partir del nombre de su carpeta.
//   Escena:  As_I_Lay_Dying-Shadows_Are_Security-2005-RNS
//            Artista-Disco-(CAT123)-WEB-FLAC-2024-GRUPO
//   A mano:  Nasum - Shift (2004),  Nasum - 2004 - Shift,  2004 - Shift  (artista = carpeta de arriba)
#include <string>

#include "scan/model.h"

// `parent` es el nombre de la carpeta de arriba: se usa como artista si el nombre no lo trae
// (vacío si no sirve, por ejemplo si es la raíz o algo como "Musica").
AlbumGuess parse_folder_name(const std::string& name, const std::string& parent);

// Nombres de carpeta que no son un artista ("mp3", "Musica", "A", "Varios"...).
bool generic_folder_name(const std::string& name);

// Datos de un tema a partir del nombre del archivo (sin extensión).
//   01-as_i_lay_dying-meaning_in_tragedy,  01 - Tema,  01. Tema,  101-artista-tema (disco 1)
struct TrackGuess {
  int disc = 0, tracknum = 0;
  std::string artist, title;
};
TrackGuess parse_track_name(const std::string& stem);
