// BiCHO's changes to mbedTLS 3.6's default configuration (TLS 1.2 and 1.3).
#pragma once

// On Windows, mbedTLS takes randomness from BCryptGenRandom, which XP lacks. That source is turned off and our
// own is used (src/net/tls_platform.cpp): RtlGenRandom on XP and later, CryptGenRandom on 98, /dev/urandom on Linux.
#define MBEDTLS_NO_PLATFORM_ENTROPY
#define MBEDTLS_ENTROPY_HARDWARE_ALT

// On Windows, mbedTLS uses gmtime_s, which XP's msvcrt.dll does not export. Ours goes instead.
#define MBEDTLS_PLATFORM_GMTIME_R_ALT

// With MinGW, mbedTLS builds its own snprintf on top of vsnprintf_s, which XP's msvcrt.dll does not export either
// (the .exe would not even start: STATUS_ENTRYPOINT_NOT_FOUND). MinGW's versions are used: they live inside the
// .exe and follow C99.
#if defined(__MINGW32__)
#define MBEDTLS_PLATFORM_SNPRINTF_MACRO __mingw_snprintf
#define MBEDTLS_PLATFORM_VSNPRINTF_MACRO __mingw_vsnprintf
#endif

// Several TLS connections at once (bicho-web serves requests in parallel): without this, PSA's global key table
// is trampled between threads and memory gets corrupted. On Windows it would need MBEDTLS_THREADING_ALT.
#if !defined(_WIN32)
#define MBEDTLS_THREADING_C
#define MBEDTLS_THREADING_PTHREAD
#endif

// No mbedTLS file functions on Windows: they list certificate folders with FindFirstFileW, which does nothing
// on 98 (tools/check_imports.sh 98 refuses it). https.cpp reads a --ca file itself. PSA's key storage lives in
// files too, and is not used.
#if defined(_WIN32)
#undef MBEDTLS_FS_IO
#undef MBEDTLS_PSA_ITS_FILE_C
#undef MBEDTLS_PSA_CRYPTO_STORAGE_C
#endif
