// Platform functions that mbedTLS asks for through mbedtls_user_config.h.
#include <cstring>
#include <ctime>

#include "mbedtls/build_info.h"
#include "mbedtls/entropy.h"
#include "mbedtls/platform_util.h"

#ifdef _WIN32
#include <windows.h>
#include <wincrypt.h>
#else
#include <cstdio>
#endif

#ifdef _WIN32
// RtlGenRandom is exported by advapi32.dll as SystemFunction036 from XP on; 98 lacks it,
// so it is fetched by hand and CryptGenRandom (present on 98) is the fallback.
static bool os_random(unsigned char* out, size_t len) {
  typedef BOOLEAN(WINAPI * RtlGenRandomFn)(PVOID, ULONG);
  static RtlGenRandomFn rtl = (RtlGenRandomFn)(void*)GetProcAddress(LoadLibraryA("advapi32.dll"), "SystemFunction036");
  if (rtl) return rtl(out, (ULONG)len) != 0;
  HCRYPTPROV prov = 0;
  if (!CryptAcquireContextA(&prov, nullptr, nullptr, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT)) return false;
  bool ok = CryptGenRandom(prov, (DWORD)len, out) != 0;
  CryptReleaseContext(prov, 0);
  return ok;
}
#endif

extern "C" int mbedtls_hardware_poll(void* data, unsigned char* output, size_t len, size_t* olen) {
  (void)data;
  *olen = 0;
#ifdef _WIN32
  if (!os_random(output, len)) return MBEDTLS_ERR_ENTROPY_SOURCE_FAILED;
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
  // In msvcrt gmtime uses per-thread memory, so copying it out is safe.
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
