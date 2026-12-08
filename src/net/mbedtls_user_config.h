// Ajustes del bicho sobre la configuración por defecto de mbedTLS 3.6 (TLS 1.2 y 1.3).
#pragma once

// En Windows, mbedTLS saca la aleatoriedad de BCryptGenRandom, que XP no tiene.
// Se desactiva esa fuente y se usa una propia (src/net/tls_platform.cpp):
// RtlGenRandom en Windows (existe desde XP) y /dev/urandom en Linux.
#define MBEDTLS_NO_PLATFORM_ENTROPY
#define MBEDTLS_ENTROPY_HARDWARE_ALT

// En Windows, mbedTLS usa gmtime_s, que el msvcrt.dll de XP no exporta. Va una propia.
#define MBEDTLS_PLATFORM_GMTIME_R_ALT

// Con MinGW, mbedTLS arma su propio snprintf encima de vsnprintf_s, que el msvcrt.dll de XP
// tampoco exporta (el .exe ni arrancaba: STATUS_ENTRYPOINT_NOT_FOUND). Se usan las versiones
// de MinGW, que quedan dentro del .exe y siguen C99.
#if defined(__MINGW32__)
#define MBEDTLS_PLATFORM_SNPRINTF_MACRO __mingw_snprintf
#define MBEDTLS_PLATFORM_VSNPRINTF_MACRO __mingw_vsnprintf
#endif
