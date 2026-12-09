#include "net/https.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "assets/assets.h"
#include "core/strutil.h"
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/entropy.h"
#include "mbedtls/error.h"
#include "mbedtls/net_sockets.h"
#include "mbedtls/ssl.h"
#include "mbedtls/x509_crt.h"
#include "psa/crypto.h"

namespace {

std::string g_ca_file;
constexpr int kSliceMs = 250;  // cada lectura espera esto como mucho: así se puede cortar

std::string mbed_err(int code) {
  char buf[200];
  mbedtls_strerror(code, buf, sizeof buf);
  char out[260];
  std::snprintf(out, sizeof out, "%s (-0x%04X)", buf, (unsigned)-code);
  return out;
}

struct Url {
  bool tls = true;
  std::string host, port, path = "/";
};

bool parse_url(const std::string& url, Url& u) {
  std::string rest;
  if (url.compare(0, 8, "https://") == 0) {
    rest = url.substr(8);
    u.port = "443";
  } else if (url.compare(0, 7, "http://") == 0) {
    rest = url.substr(7);
    u.tls = false;
    u.port = "80";
  } else {
    return false;
  }
  size_t slash = rest.find('/');
  std::string hostport = rest.substr(0, slash);
  if (slash != std::string::npos) u.path = rest.substr(slash);
  size_t colon = hostport.find(':');
  u.host = hostport.substr(0, colon);
  if (colon != std::string::npos) u.port = hostport.substr(colon + 1);
  return !u.host.empty();
}

// Todo el estado de una conexión, liberado al salir. En http:// solo se usa `net`.
struct Conn {
  mbedtls_net_context net;
  mbedtls_ssl_context ssl;
  mbedtls_ssl_config conf;
  mbedtls_x509_crt ca;
  mbedtls_entropy_context entropy;
  mbedtls_ctr_drbg_context drbg;
  bool tls = false;
  Conn() {
    mbedtls_net_init(&net);
    mbedtls_ssl_init(&ssl);
    mbedtls_ssl_config_init(&conf);
    mbedtls_x509_crt_init(&ca);
    mbedtls_entropy_init(&entropy);
    mbedtls_ctr_drbg_init(&drbg);
  }
  ~Conn() {
    mbedtls_net_free(&net);
    mbedtls_ssl_free(&ssl);
    mbedtls_ssl_config_free(&conf);
    mbedtls_x509_crt_free(&ca);
    mbedtls_ctr_drbg_free(&drbg);
    mbedtls_entropy_free(&entropy);
  }
  int write(const unsigned char* p, size_t n) {
    return tls ? mbedtls_ssl_write(&ssl, p, n) : mbedtls_net_send(&net, p, n);
  }
  int read(unsigned char* p, size_t n) {
    return tls ? mbedtls_ssl_read(&ssl, p, n) : mbedtls_net_recv_timeout(&net, p, n, kSliceMs);
  }
};

std::string verify_problem(uint32_t flags) {
  if (flags & (MBEDTLS_X509_BADCERT_EXPIRED | MBEDTLS_X509_BADCERT_FUTURE))
    return "el certificado del servidor no es v\xC3\xA1lido para la fecha de esta PC: "
           "revis\xC3\xA1 que el reloj est\xC3\xA9 bien";
  if (flags & MBEDTLS_X509_BADCERT_NOT_TRUSTED)
    return "no conf\xC3\xADo en el certificado del servidor (falta la CA ra\xC3\xADz): "
           "actualiz\xC3\xA1 cacert.pem con ca_file= en el ini";
  if (flags & MBEDTLS_X509_BADCERT_CN_MISMATCH) return "el certificado es de otro servidor";
  char buf[512];
  mbedtls_x509_crt_verify_info(buf, sizeof buf, "", flags);
  return std::string("certificado rechazado: ") + buf;
}

double now_ms() {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// Valor de una cabecera (sin mayúsculas en el nombre), o vacío.
std::string header_value(const std::string& head, const char* name) {
  std::string lname = lower_ascii(name);
  for (const std::string& line : split(head, '\n')) {
    size_t c = line.find(':');
    if (c == std::string::npos) continue;
    if (lower_ascii(trim(line.substr(0, c))) == lname) return trim(line.substr(c + 1));
  }
  return "";
}

// ¿Ya llegó toda la respuesta? (para no esperar el cierre si el servidor no cierra enseguida)
bool complete(const std::string& resp) {
  size_t he = resp.find("\r\n\r\n");
  if (he == std::string::npos) return false;
  std::string head = resp.substr(0, he);
  std::string cl = header_value(head, "Content-Length");
  if (!cl.empty()) return resp.size() >= he + 4 + (size_t)std::atoll(cl.c_str());
  if (lower_ascii(header_value(head, "Transfer-Encoding")).find("chunked") != std::string::npos) {
    std::string out;
    return http_dechunk(resp.substr(he + 4), out);
  }
  return false;
}

}  // namespace

void https_set_ca_file(const std::string& ca_file) { g_ca_file = ca_file; }

bool http_dechunk(const std::string& in, std::string& out) {
  out.clear();
  size_t i = 0;
  for (;;) {
    size_t eol = in.find("\r\n", i);
    if (eol == std::string::npos) return false;
    size_t n = std::strtoul(in.substr(i, eol - i).c_str(), nullptr, 16);  // ignora ";ext"
    i = eol + 2;
    if (n == 0) return true;
    if (i + n > in.size()) {
      out.append(in, i, std::string::npos);
      return false;
    }
    out.append(in, i, n);
    i += n + 2;  // CRLF después de cada pedazo
  }
}

HttpsResult http_request(const std::string& method, const std::string& url, const std::vector<std::string>& headers,
                         const std::string& body, const HttpOptions& opt) {
  HttpsResult r;
  Url u;
  if (!parse_url(url, u)) {
    r.error = "URL inv\xC3\xA1lida (tiene que empezar con http:// o https://): " + url;
    return r;
  }
  double deadline = now_ms() + opt.timeout_ms;
  auto cancelled = [&] { return opt.cancel && opt.cancel->load(); };

  Conn t;
  t.tls = u.tls;
  int rc;
  if (u.tls) {
    static bool psa_ready = false;
    if (!psa_ready) {
      if (psa_crypto_init() != PSA_SUCCESS) {
        r.error = "no pude iniciar la criptograf\xC3\xAD" "a (psa_crypto_init)";
        return r;
      }
      psa_ready = true;
    }
    const char* pers = "bicho";
    if ((rc = mbedtls_ctr_drbg_seed(&t.drbg, mbedtls_entropy_func, &t.entropy, (const unsigned char*)pers,
                                    std::strlen(pers))) != 0) {
      r.error = "sin fuente de aleatoriedad: " + mbed_err(rc);
      return r;
    }
    // Certificados raíz.
    if (!g_ca_file.empty()) {
      rc = mbedtls_x509_crt_parse_file(&t.ca, g_ca_file.c_str());
    } else {
      const Asset* a = asset_find("cacert.pem");
      rc = a ? mbedtls_x509_crt_parse(&t.ca, a->data, a->size + 1) : -1;  // +1: el embebido termina en '\0'
    }
    if (rc < 0) {
      r.error = "no pude leer los certificados ra\xC3\xADz: " + mbed_err(rc);
      return r;
    }
  }

  if ((rc = mbedtls_net_connect(&t.net, u.host.c_str(), u.port.c_str(), MBEDTLS_NET_PROTO_TCP)) != 0) {
    r.error = "no llego a " + u.host + ":" + u.port +
              (u.tls ? " (\xC2\xBFhay internet?)" : " (¿está prendido?)") + ": " + mbed_err(rc);
    return r;
  }
  if (cancelled()) {
    r.cancelled = true;
    r.error = "cortado";
    return r;
  }

  if (u.tls) {
    mbedtls_ssl_config_defaults(&t.conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM,
                                MBEDTLS_SSL_PRESET_DEFAULT);
    mbedtls_ssl_conf_authmode(&t.conf, MBEDTLS_SSL_VERIFY_REQUIRED);  // nunca sin verificar
    mbedtls_ssl_conf_ca_chain(&t.conf, &t.ca, nullptr);
    mbedtls_ssl_conf_rng(&t.conf, mbedtls_ctr_drbg_random, &t.drbg);
    mbedtls_ssl_conf_read_timeout(&t.conf, (uint32_t)kSliceMs);
    if ((rc = mbedtls_ssl_setup(&t.ssl, &t.conf)) != 0 ||
        (rc = mbedtls_ssl_set_hostname(&t.ssl, u.host.c_str())) != 0) {
      r.error = "configuraci\xC3\xB3n TLS: " + mbed_err(rc);
      return r;
    }
    mbedtls_ssl_set_bio(&t.ssl, &t.net, mbedtls_net_send, mbedtls_net_recv, mbedtls_net_recv_timeout);
    while ((rc = mbedtls_ssl_handshake(&t.ssl)) != 0) {
      if (rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
      if (rc == MBEDTLS_ERR_SSL_TIMEOUT && !cancelled() && now_ms() < deadline) continue;
      uint32_t flags = mbedtls_ssl_get_verify_result(&t.ssl);
      r.error = (flags && flags != (uint32_t)-1) ? verify_problem(flags) : "fall\xC3\xB3 el saludo TLS: " + mbed_err(rc);
      return r;
    }
    r.tls_version = mbedtls_ssl_get_version(&t.ssl);
    r.cipher = mbedtls_ssl_get_ciphersuite(&t.ssl);
  }

  // Pedido HTTP/1.1.
  std::string hostport = u.host;
  if ((u.tls && u.port != "443") || (!u.tls && u.port != "80")) hostport += ":" + u.port;
  // Wikimedia pide nombre, versión y un contacto en el User-Agent; si no, bloquea sin aviso.
  // TODO antes de vender: la página o el mail del proyecto (no el de una persona).
  std::string req = method + " " + u.path + " HTTP/1.1\r\nHost: " + hostport +
                    "\r\nUser-Agent: ElBichoMusical/0.6 (reproductor de musica; contacto pendiente)\r\n"
                    "Accept: */*\r\nConnection: close\r\n";
  for (const std::string& h : headers) req += h + "\r\n";
  if (!body.empty() || method == "POST") req += "Content-Length: " + std::to_string(body.size()) + "\r\n";
  req += "\r\n" + body;
  size_t sent = 0;
  while (sent < req.size()) {
    rc = t.write((const unsigned char*)req.data() + sent, req.size() - sent);
    if (rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
    if (rc < 0) {
      r.error = "no pude mandar el pedido: " + mbed_err(rc);
      return r;
    }
    sent += (size_t)rc;
  }

  // Respuesta: hasta que el servidor cierra o llegó todo lo que anunció.
  std::string resp;
  unsigned char buf[8192];
  for (;;) {
    if (cancelled()) {
      r.cancelled = true;
      r.error = "cortado";
      return r;
    }
    if (now_ms() > deadline) {
      r.timed_out = true;
      r.error = "no contest\xC3\xB3 en " + std::to_string(opt.timeout_ms / 1000) + " s";
      return r;
    }
    rc = t.read(buf, sizeof buf);
    if (rc == MBEDTLS_ERR_SSL_TIMEOUT || rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
    if (rc == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET) continue;  // TLS 1.3
    if (rc == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY || rc == 0) break;
    if (rc < 0) {
      if (resp.empty()) {
        r.error = "no lleg\xC3\xB3 respuesta: " + mbed_err(rc);
        return r;
      }
      break;  // algunos servidores cortan sin close_notify
    }
    resp.append((const char*)buf, (size_t)rc);
    if (resp.size() > opt.max_body + 16384) break;
    if (complete(resp)) break;
  }

  // "HTTP/1.1 401 Unauthorized"
  if (resp.compare(0, 5, "HTTP/") != 0) {
    r.error = "la respuesta no es HTTP";
    return r;
  }
  size_t sp = resp.find(' ');
  r.status = std::atoi(resp.c_str() + sp + 1);
  size_t hdr_end = resp.find("\r\n\r\n");
  if (hdr_end != std::string::npos) {
    std::string head = resp.substr(0, hdr_end), raw = resp.substr(hdr_end + 4);
    if (lower_ascii(header_value(head, "Transfer-Encoding")).find("chunked") != std::string::npos) {
      std::string out;
      http_dechunk(raw, out);
      raw = out;
    }
    r.body = raw.substr(0, opt.max_body);
  }
  r.ok = true;
  if (u.tls) mbedtls_ssl_close_notify(&t.ssl);
  return r;
}
