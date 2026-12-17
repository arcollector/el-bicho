#pragma once
// Utilidades de texto en UTF-8 que usan el escáner, el índice y la configuración.
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

std::string trim(std::string_view s);
std::vector<std::string> split(std::string_view s, char sep);   // sin recortar
std::string lower_ascii(std::string_view s);
bool iequals_ascii(std::string_view a, std::string_view b);
bool starts_with(std::string_view s, std::string_view p);
bool ends_with_icase(std::string_view s, std::string_view suffix);

// Decodifica un codepoint en `s[i]` y avanza `i`. Bytes inválidos se leen como U+FFFD.
uint32_t utf8_next(std::string_view s, size_t& i);
void utf8_put(std::string& out, uint32_t cp);
bool valid_utf8(std::string_view s);

// Texto de 8 bits → UTF-8.
std::string cp437_to_utf8(std::string_view s);
std::string cp1252_to_utf8(std::string_view s);

// Para comparar nombres de artistas: minúsculas, sin acentos, sin "the " adelante, sin
// puntuación y con un solo espacio. "The Screams Of Widow's Son" → "screams of widows son".
std::string norm_name(std::string_view s);

// 1842 → "1.842" (como en el mock).
std::string thousands(int64_t n);
std::string format_time(int seconds);  // 3:41 → "03:41"; 1:02:03 → "1:02:03"
