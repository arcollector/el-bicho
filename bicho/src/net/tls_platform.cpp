// Funciones de plataforma que mbedTLS pide por la configuración de mbedtls_user_config.h.
#include <cstring>
#include <ctime>

#include "mbedtls/build_info.h"
#include "mbedtls/entropy.h"
#include "mbedtls/platform_util.h"

#ifdef _WIN32
#include <windows.h>
// RtlGenRandom: se exporta de advapi32.dll como SystemFunction036 desde Windows XP.
extern "C" BOOLEAN NTAPI SystemFunction036(PVOID buffer, ULONG length);
#else
#include <cstdio>
#endif

extern "C" int mbedtls_hardware_poll(void* data, unsigned char* output, size_t len, size_t* olen) {
  (void)data;
  *olen = 0;
#ifdef _WIN32
  if (!SystemFunction036(output, (ULONG)len)) return MBEDTLS_ERR_ENTROPY_SOURCE_FAILED;
#else
  FILE* f = std::fopen("/dev/urandom", "rb");
  if (!f) return MBEDTLS_ERR_ENTROPY_SOURCE_FAILED;
  size_t n = std::fread(output, 1, len, f);
  std::fclose(f);
  if (n != len) return MBEDTLS_ERR_ENTROPY_SOURCE_FAILED;
#endif
  *olen = len;
  return 0;
}

extern "C" struct tm* mbedtls_platform_gmtime_r(const mbedtls_time_t* tt, struct tm* tm_buf) {
#ifdef _WIN32
  // En msvcrt, gmtime usa memoria por hilo: es seguro copiarlo.
  time_t t = (time_t)*tt;
  struct tm* r = gmtime(&t);
  if (!r) return nullptr;
  std::memcpy(tm_buf, r, sizeof(*tm_buf));
  return tm_buf;
#else
  time_t t = (time_t)*tt;
  return gmtime_r(&t, tm_buf);
#endif
}
