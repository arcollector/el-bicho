#include "net/license.h"

#include <cstring>
#include <vector>

#include "mbedtls/bignum.h"
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/ecdsa.h"
#include "mbedtls/ecp.h"
#include "mbedtls/entropy.h"
#include "mbedtls/sha256.h"

const char* const kBuyUrl = "https://mosquita-software.itch.io/bicho";

namespace {

// La clave pública del bicho (sale de "bicho-keygen new"). La privada que le corresponde no está acá.
const char* const kPublicKey =
    "04ec78c52504432dda6864296ac66a19c5e2b1ef0018630e9727a12760e866bd39d31c8fabd421f110dfb6c300e494e296a1516219db357462c7b8c62811180c3b";

// Seriales que se filtraron: no valen más (se suman en cada versión).
const uint32_t kBlocked[] = {0};

const char kAlphabet[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";  // Base32 de Crockford: sin I, L, O, U
constexpr size_t kBytes = 68, kHead = 4, kChars = (kBytes * 8 + 4) / 5;  // 109 letras

int b32_value(char c) {
  if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
  if (c == 'O') c = '0';
  if (c == 'I' || c == 'L') c = '1';
  const char* p = std::strchr(kAlphabet, c);
  return c && p ? (int)(p - kAlphabet) : -1;
}

std::string b32_encode(const unsigned char* data, size_t n) {
  std::string out;
  unsigned buf = 0;
  int bits = 0;
  for (size_t i = 0; i < n; ++i) {
    buf = (buf << 8) | data[i];
    bits += 8;
    while (bits >= 5) {
      out += kAlphabet[(buf >> (bits - 5)) & 31];
      bits -= 5;
    }
  }
  if (bits > 0) out += kAlphabet[(buf << (5 - bits)) & 31];
  return out;
}

bool b32_decode(const std::string& s, std::vector<unsigned char>& out) {
  unsigned buf = 0;
  int bits = 0;
  for (char c : s) {
    int v = b32_value(c);
    if (v < 0) return false;
    buf = (buf << 5) | (unsigned)v;
    bits += 5;
    if (bits >= 8) {
      out.push_back((unsigned char)(buf >> (bits - 8)));
      bits -= 8;
    }
  }
  return (buf & ((1u << bits) - 1)) == 0;  // lo que sobra al final, en cero
}

bool from_hex(const std::string& h, std::vector<unsigned char>& out) {
  if (h.size() % 2) return false;
  for (size_t i = 0; i < h.size(); i += 2) {
    int v = 0;
    for (int k = 0; k < 2; ++k) {
      char c = h[i + k];
      int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
      if (d < 0) return false;
      v = v * 16 + d;
    }
    out.push_back((unsigned char)v);
  }
  return true;
}

std::string to_hex(const unsigned char* p, size_t n) {
  static const char k[] = "0123456789abcdef";
  std::string s;
  for (size_t i = 0; i < n; ++i) {
    s += k[p[i] >> 4];
    s += k[p[i] & 15];
  }
  return s;
}

void digest(const unsigned char* head, unsigned char out[32]) {
  unsigned char msg[12 + kHead];
  std::memcpy(msg, "bicho serial", 12);
  std::memcpy(msg + 12, head, kHead);
  mbedtls_sha256(msg, sizeof msg, out, 0);
}

// Aleatoriedad para crear claves y para el "cegado" al firmar (la firma misma es determinística).
struct Rng {
  mbedtls_entropy_context ent;
  mbedtls_ctr_drbg_context drbg;
  bool ok = false;
  Rng() {
    mbedtls_entropy_init(&ent);
    mbedtls_ctr_drbg_init(&drbg);
    ok = mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &ent, (const unsigned char*)"bicho-keygen", 12) == 0;
  }
  ~Rng() {
    mbedtls_ctr_drbg_free(&drbg);
    mbedtls_entropy_free(&ent);
  }
};

struct Curve {
  mbedtls_ecp_group grp;
  Curve() {
    mbedtls_ecp_group_init(&grp);
    mbedtls_ecp_group_load(&grp, MBEDTLS_ECP_DP_SECP256R1);
  }
  ~Curve() { mbedtls_ecp_group_free(&grp); }
};

}  // namespace

SerialCheck serial_check(const std::string& text, uint32_t* number, const std::string& pub_hex) {
  std::string s;
  for (char c : text)
    if (c != '-' && c != ' ' && c != '\t' && c != '\r' && c != '\n') s += c;
  if (s.empty()) return SerialCheck::Empty;
  if (s.size() > 5 && b32_value(s[0]) >= 0) {
    std::string head = s.substr(0, 5);
    for (char& c : head) c = (char)(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c);
    if (head == "BICHO") s = s.substr(5);
  }
  std::vector<unsigned char> raw;
  if (s.size() != kChars || !b32_decode(s, raw) || raw.size() != kBytes || raw[0] != 1) return SerialCheck::Malformed;
  uint32_t n = (uint32_t)raw[1] << 16 | (uint32_t)raw[2] << 8 | raw[3];
  std::vector<unsigned char> pub;
  if (!from_hex(pub_hex.empty() ? kPublicKey : pub_hex, pub) || pub.empty()) return SerialCheck::BadSignature;

  unsigned char hash[32];
  digest(raw.data(), hash);
  Curve c;
  mbedtls_ecp_point q;
  mbedtls_mpi r, sg;
  mbedtls_ecp_point_init(&q);
  mbedtls_mpi_init(&r);
  mbedtls_mpi_init(&sg);
  bool good = mbedtls_ecp_point_read_binary(&c.grp, &q, pub.data(), pub.size()) == 0 &&
              mbedtls_mpi_read_binary(&r, raw.data() + kHead, 32) == 0 &&
              mbedtls_mpi_read_binary(&sg, raw.data() + kHead + 32, 32) == 0 &&
              mbedtls_ecdsa_verify(&c.grp, hash, sizeof hash, &q, &r, &sg) == 0;
  mbedtls_ecp_point_free(&q);
  mbedtls_mpi_free(&r);
  mbedtls_mpi_free(&sg);
  if (!good) return SerialCheck::BadSignature;
  for (uint32_t b : kBlocked)
    if (b && b == n) return SerialCheck::Blocked;
  if (number) *number = n;
  return SerialCheck::Ok;
}

bool serial_new_key(std::string* priv_hex, std::string* pub_hex) {
  Rng rng;
  if (!rng.ok) return false;
  Curve c;
  mbedtls_mpi d;
  mbedtls_ecp_point q;
  mbedtls_mpi_init(&d);
  mbedtls_ecp_point_init(&q);
  unsigned char dbuf[32], qbuf[65];
  size_t qlen = 0;
  bool ok = mbedtls_ecp_gen_keypair(&c.grp, &d, &q, mbedtls_ctr_drbg_random, &rng.drbg) == 0 &&
            mbedtls_mpi_write_binary(&d, dbuf, 32) == 0 &&
            mbedtls_ecp_point_write_binary(&c.grp, &q, MBEDTLS_ECP_PF_UNCOMPRESSED, &qlen, qbuf, sizeof qbuf) == 0 &&
            qlen == 65;
  if (ok) {
    *priv_hex = to_hex(dbuf, 32);
    *pub_hex = to_hex(qbuf, 65);
  }
  std::memset(dbuf, 0, sizeof dbuf);
  mbedtls_mpi_free(&d);
  mbedtls_ecp_point_free(&q);
  return ok;
}

std::string serial_make(const std::string& priv_hex, uint32_t number) {
  std::vector<unsigned char> priv;
  if (number == 0 || number > 0xFFFFFF || !from_hex(priv_hex, priv) || priv.size() != 32) return "";
  unsigned char raw[kBytes] = {1, (unsigned char)(number >> 16), (unsigned char)(number >> 8), (unsigned char)number};
  unsigned char hash[32];
  digest(raw, hash);
  Rng rng;
  Curve c;
  mbedtls_mpi d, r, s;
  mbedtls_mpi_init(&d);
  mbedtls_mpi_init(&r);
  mbedtls_mpi_init(&s);
  bool ok = rng.ok && mbedtls_mpi_read_binary(&d, priv.data(), 32) == 0 &&
            mbedtls_ecdsa_sign_det_ext(&c.grp, &r, &s, &d, hash, sizeof hash, MBEDTLS_MD_SHA256, mbedtls_ctr_drbg_random,
                                       &rng.drbg) == 0 &&
            mbedtls_mpi_write_binary(&r, raw + kHead, 32) == 0 && mbedtls_mpi_write_binary(&s, raw + kHead + 32, 32) == 0;
  mbedtls_mpi_free(&d);
  mbedtls_mpi_free(&r);
  mbedtls_mpi_free(&s);
  std::fill(priv.begin(), priv.end(), 0);
  if (!ok) return "";
  std::string b = b32_encode(raw, kBytes), out = "BICHO";
  for (size_t i = 0; i < b.size(); i += 5) out += "-" + b.substr(i, 5);
  return out;
}

int trial_days_left(int64_t since, int64_t seen, int64_t now) {
  if (since <= 0) return kTrialDays;
  if (seen > now) now = seen;
  int64_t used = now > since ? (now - since) / 86400 : 0;
  return used >= kTrialDays ? 0 : (int)(kTrialDays - used);
}
