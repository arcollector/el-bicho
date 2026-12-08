#include "net/https.h"

#include <cstdio>
#include <cstring>

#include "assets/assets.h"
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/entropy.h"
#include "mbedtls/error.h"
#include "mbedtls/net_sockets.h"
#include "mbedtls/ssl.h"
#include "mbedtls/x509_crt.h"
#include "psa/crypto.h"

namespace {

std::string g_ca_file;

std::string mbed_err(int code) {
  char buf[200];
  mbedtls_strerror(code, buf, sizeof buf);
  char out[260];
  std::snprintf(out, sizeof out, "%s (-0x%04X)", buf, (unsigned)-code);
  return out;
}

struct Url {
  std::string host, port = "443", path = "/";
};

bool parse_url(const std::string& url, Url& u) {
  const std::string pre = "https://";
  if (url.compare(0, pre.size(), pre) != 0) return false;
  std::string rest = url.substr(pre.size());
  size_t slash = rest.find('/');
  std::string hostport = rest.substr(0, slash);
  if (slash != std::string::npos) u.path = rest.substr(slash);
  size_t colon = hostport.find(':');
  u.host = hostport.substr(0, colon);
  if (colon != std::string::npos) u.port = hostport.substr(colon + 1);
  return !u.host.empty();
}

// Todo el estado de una conexión TLS, liberado al salir.
struct Tls {
  mbedtls_net_context net;
  mbedtls_ssl_context ssl;
  mbedtls_ssl_config conf;
  mbedtls_x509_crt ca;
  mbedtls_entropy_context entropy;
  mbedtls_ctr_drbg_context drbg;
  Tls() {
    mbedtls_net_init(&net);
    mbedtls_ssl_init(&ssl);
    mbedtls_ssl_config_init(&conf);
    mbedtls_x509_crt_init(&ca);
    mbedtls_entropy_init(&entropy);
    mbedtls_ctr_drbg_init(&drbg);
  }
  ~Tls() {
    mbedtls_net_free(&net);
    mbedtls_ssl_free(&ssl);
    mbedtls_ssl_config_free(&conf);
    mbedtls_x509_crt_free(&ca);
    mbedtls_ctr_drbg_free(&drbg);
    mbedtls_entropy_free(&entropy);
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

}  // namespace

void https_set_ca_file(const std::string& ca_file) { g_ca_file = ca_file; }

HttpsResult https_request(const std::string& method, const std::string& url, const std::vector<std::string>& headers,
                          const std::string& body, size_t max_body, int timeout_ms) {
  HttpsResult r;
  Url u;
  if (!parse_url(url, u)) {
    r.error = "URL inv\xC3\xA1lida (tiene que empezar con https://): " + url;
    return r;
  }

  static bool psa_ready = false;
  if (!psa_ready) {
    if (psa_crypto_init() != PSA_SUCCESS) {
      r.error = "no pude iniciar la criptograf\xC3\xAD" "a (psa_crypto_init)";
      return r;
    }
    psa_ready = true;
  }

  Tls t;
  int rc;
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

  if ((rc = mbedtls_net_connect(&t.net, u.host.c_str(), u.port.c_str(), MBEDTLS_NET_PROTO_TCP)) != 0) {
    r.error = "no llego a " + u.host + ":" + u.port + " (\xC2\xBFhay internet?): " + mbed_err(rc);
    return r;
  }

  mbedtls_ssl_config_defaults(&t.conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM,
                              MBEDTLS_SSL_PRESET_DEFAULT);
  mbedtls_ssl_conf_authmode(&t.conf, MBEDTLS_SSL_VERIFY_REQUIRED);  // nunca sin verificar
  mbedtls_ssl_conf_ca_chain(&t.conf, &t.ca, nullptr);
  mbedtls_ssl_conf_rng(&t.conf, mbedtls_ctr_drbg_random, &t.drbg);
  mbedtls_ssl_conf_read_timeout(&t.conf, (uint32_t)timeout_ms);
  if ((rc = mbedtls_ssl_setup(&t.ssl, &t.conf)) != 0 || (rc = mbedtls_ssl_set_hostname(&t.ssl, u.host.c_str())) != 0) {
    r.error = "configuraci\xC3\xB3n TLS: " + mbed_err(rc);
    return r;
  }
  mbedtls_ssl_set_bio(&t.ssl, &t.net, mbedtls_net_send, mbedtls_net_recv, mbedtls_net_recv_timeout);

  while ((rc = mbedtls_ssl_handshake(&t.ssl)) != 0) {
    if (rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
    uint32_t flags = mbedtls_ssl_get_verify_result(&t.ssl);
    r.error = (flags && flags != (uint32_t)-1) ? verify_problem(flags) : "fall\xC3\xB3 el saludo TLS: " + mbed_err(rc);
    return r;
  }
  r.tls_version = mbedtls_ssl_get_version(&t.ssl);
  r.cipher = mbedtls_ssl_get_ciphersuite(&t.ssl);

  // Pedido HTTP/1.1.
  std::string req = method + " " + u.path + " HTTP/1.1\r\nHost: " + u.host +
                    "\r\nUser-Agent: bicho/0.1\r\nAccept: */*\r\nConnection: close\r\n";
  for (const std::string& h : headers) req += h + "\r\n";
  if (!body.empty() || method == "POST") req += "Content-Length: " + std::to_string(body.size()) + "\r\n";
  req += "\r\n" + body;
  size_t sent = 0;
  while (sent < req.size()) {
    rc = mbedtls_ssl_write(&t.ssl, (const unsigned char*)req.data() + sent, req.size() - sent);
    if (rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
    if (rc < 0) {
      r.error = "no pude mandar el pedido: " + mbed_err(rc);
      return r;
    }
    sent += (size_t)rc;
  }

  // Respuesta: se lee hasta que el servidor cierra (Connection: close).
  std::string resp;
  unsigned char buf[4096];
  for (;;) {
    rc = mbedtls_ssl_read(&t.ssl, buf, sizeof buf);
    if (rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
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
    if (resp.size() > max_body + 16384) break;
  }

  // "HTTP/1.1 401 Unauthorized"
  if (resp.compare(0, 5, "HTTP/") != 0) {
    r.error = "la respuesta no es HTTP";
    return r;
  }
  size_t sp = resp.find(' ');
  r.status = std::atoi(resp.c_str() + sp + 1);
  size_t hdr_end = resp.find("\r\n\r\n");
  if (hdr_end != std::string::npos) r.body = resp.substr(hdr_end + 4, max_body);
  r.ok = true;
  mbedtls_ssl_close_notify(&t.ssl);
  return r;
}
