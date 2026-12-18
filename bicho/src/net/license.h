// El serial del bicho: pago único en itch.io. Cada comprador recibe uno (itch.io los reparte de una
// lista: Distribute → External keys → "Other"). Va firmado con ECDSA P-256: el programa trae solo la
// clave pública y lo verifica sin internet. La privada vive fuera del repo (bicho-keygen la usa).
//
// Formato: "BICHO-" + Base32 de Crockford en grupos de 5, de 68 bytes:
//   [formato = 1] [número de serial: 3 bytes] [firma: r y s, 32 bytes cada uno]
// La firma es sobre SHA-256("bicho serial" + los 4 primeros bytes).
#pragma once
#include <cstdint>
#include <string>

enum class SerialCheck { Ok, Empty, Malformed, BadSignature, Blocked };

// Mira el serial pegado por el usuario (con o sin "BICHO-", guiones, espacios, minúsculas, O por 0).
// `number`: su número, si es bueno. `pub_hex`: otra clave pública (las pruebas); vacío = la del bicho.
SerialCheck serial_check(const std::string& text, uint32_t* number = nullptr, const std::string& pub_hex = "");

// Para bicho-keygen y las pruebas. La privada y la pública, en hex (32 y 65 bytes).
bool serial_new_key(std::string* priv_hex, std::string* pub_hex);
// Un serial nuevo con ese número (1 .. 16.777.215), firmado con la privada. Vacío si algo falla.
std::string serial_make(const std::string& priv_hex, uint32_t number);

// La prueba: todo anda kTrialDays días desde el primer arranque; después, solo la pantalla del serial.
constexpr int kTrialDays = 14;
// Días que quedan (0 = se terminó). `since`: el primer arranque; `seen`: la fecha más nueva que vio el
// bicho; `now`: la de ahora (segundos desde 1970). Atrasar el reloj no regala días: cuenta la más nueva.
int trial_days_left(int64_t since, int64_t seen, int64_t now);

// Dónde se compra (el botón de la pantalla del serial). Vacío mientras no esté la página de itch.io.
extern const char* const kBuyUrl;
