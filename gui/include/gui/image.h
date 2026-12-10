#pragma once
#include <cstddef>

#include "gui/canvas.h"

// Decodifica PNG o JPEG desde memoria. Imagen vacía si falla.
Image image_decode(const unsigned char* data, size_t size);

// Achica (o agranda) con promedio de área: se ve bien al bajar mucho de tamaño, como el logo de 1024 a 20.
Image image_scale(const Image& src, int w, int h);

// Tapa de mentira para el showcase: degradé oscuro con ruido, hasta que haya tapas reales (fase 4).
Image image_placeholder_cover(int size);
