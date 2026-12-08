// Implementaciones de las librerías stb (de un solo header). Se compilan una sola vez, acá.
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb/stb_truetype.h"

#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STB_IMAGE_IMPLEMENTATION
#include "stb/stb_image.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb/stb_image_write.h"
