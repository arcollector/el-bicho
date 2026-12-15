#pragma once
// La tapa de un disco: folder.jpg / cover.jpg / front.jpg en la carpeta y, si no hay, la imagen
// guardada en los tags. Se achica a un cuadrado de `size` px (recortando lo que sobra).
#include <string>

#include "gui/canvas.h"

Image find_cover(const std::string& album_dir, const std::string& first_track, int size);

// La de un disco del índice: de su carpeta, o la que da el servidor si es de uno (scan/remote.h).
class Library;
Image album_cover(const Library& lib, int album, int size);
