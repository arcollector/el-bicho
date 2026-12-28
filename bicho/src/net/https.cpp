#include "net/https.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <memory>

#include "assets/assets.h"
#include "core/i18n.h"
#include "core/strutil.h"
#include "os/fs.h"
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/entropy.h"
#include "mbedtls/error.h"
#include "mbedtls/net_sockets.h"
#include "mbedtls/ssl.h"
#include "mbedtls/x509_crt.h"
#include "psa/crypto.h"

namespace {

std::string g_ca_file;
bool g_keep_alive = false;  // feature flag ([network] keep_alive): reusar la conexión entre pedidos al mismo servidor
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
  std::string version, cipher;  // del handshake, para informar también cuando se reusa la conexión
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

// This PC's date, to show it when a certificate fails by date (a 98 with its clock in 2007, say).
std::string today() {
  time_t now = time(nullptr);
  struct tm* tm = localtime(&now);
  char buf[40] = "?";
  if (tm) std::snprintf(buf, sizeof buf, "%04d-%02d-%02d", tm->tm_year + 1900, tm->tm_mon + 1, tm->tm_mday);
  return buf;
}

std::string verify_problem(uint32_t flags) {
  if (flags & (MBEDTLS_X509_BADCERT_EXPIRED | MBEDTLS_X509_BADCERT_FUTURE))
    return ::t("net.cert_date", {{"date", today()}});
  if (flags & MBEDTLS_X509_BADCERT_NOT_TRUSTED)
    return ::t("net.cert_untrusted");
  if (flags & MBEDTLS_X509_BADCERT_CN_MISMATCH) return ::t("net.cert_other");
  char buf[512];
  mbedtls_x509_crt_verify_info(buf, sizeof buf, "", flags);
  return ::t("net.cert_rejected", {{"error", buf}});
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

// Has the whole response arrived? (so as not to wait for the close when the server doesn't close right away)
// Called after every read with the response so far: it picks up where it stopped, so a big chunked
// answer is walked once and not again from the start on every read (seconds on a Windows 98 PC).
struct BodyEnd {
  size_t he = std::string::npos;  // where the headers end
  bool chunked = false;
  long long length = -1;  // Content-Length
  size_t pos = 0;         // chunked: the next chunk-size line
  bool done = false;

  bool check(const std::string& resp) {
    if (done) return true;
    if (he == std::string::npos) {
      he = resp.find("\r\n\r\n");
      if (he == std::string::npos) return false;
      std::string head = resp.substr(0, he);
      std::string cl = header_value(head, "Content-Length");
      if (!cl.empty()) length = std::atoll(cl.c_str());
      else chunked = lower_ascii(header_value(head, "Transfer-Encoding")).find("chunked") != std::string::npos;
      pos = he + 4;
    }
    if (length >= 0) return done = resp.size() >= he + 4 + (size_t)length;
    if (!chunked) return false;
    for (;;) {
      size_t eol = resp.find("\r\n", pos);
      if (eol == std::string::npos) return false;
      size_t n = std::strtoul(resp.substr(pos, eol - pos).c_str(), nullptr, 16);  // ignores ";ext"
      if (n == 0) return done = true;
      if (eol + 2 + n + 2 > resp.size()) return false;
      pos = eol + 2 + n + 2;
    }
  }
};

}  // namespace

void https_set_ca_file(const std::string& ca_file) { g_ca_file = ca_file; }

void https_set_keep_alive(bool on) { g_keep_alive = on; }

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

// Abre la conexión (TCP, y TLS si va). null y deja r.error si falla. Guarda versión y cipher en la
// Conn, para informarlos también cuando después se reusa.
std::unique_ptr<Conn> open_conn(const Url& u, double deadline, const std::atomic<bool>* cancel, HttpsResult& r) {
  auto t = std::make_unique<Conn>();
  t->tls = u.tls;
  int rc;
  auto cancelled = [&] { return cancel && cancel->load(); };
  if (u.tls) {
    static bool psa_ready = false;
    if (!psa_ready) {
      if (psa_crypto_init() != PSA_SUCCESS) {
        r.error = ::t("net.crypto_init");
        return nullptr;
      }
      psa_ready = true;
    }
    const char* pers = "bicho";
    if ((rc = mbedtls_ctr_drbg_seed(&t->drbg, mbedtls_entropy_func, &t->entropy, (const unsigned char*)pers,
                                    std::strlen(pers))) != 0) {
      r.error = ::t("net.no_entropy", {{"error", mbed_err(rc)}});
      return nullptr;
    }
    // Root certificates. A --ca file is read with our own read_file: mbedTLS's file functions are off on
    // Windows (they list folders with FindFirstFileW, which does nothing on 98).
    if (!g_ca_file.empty()) {
      std::string pem;
      rc = read_file(g_ca_file, pem) ? mbedtls_x509_crt_parse(&t->ca, (const unsigned char*)pem.c_str(), pem.size() + 1)
                                     : -1;  // +1: PEM must end in '\0'
    } else {
      const Asset* a = asset_find("cacert.pem");
      rc = a ? mbedtls_x509_crt_parse(&t->ca, a->data, a->size + 1) : -1;  // +1: the embedded one ends in '\0'
    }
    if (rc < 0) {
      r.error = ::t("net.ca_read", {{"error", mbed_err(rc)}});
      return nullptr;
    }
  }

  if ((rc = mbedtls_net_connect(&t->net, u.host.c_str(), u.port.c_str(), MBEDTLS_NET_PROTO_TCP)) != 0) {
    r.error = ::t(u.tls ? "net.unreachable_internet" : "net.unreachable_local",
                  {{"host", u.host + ":" + u.port}, {"error", mbed_err(rc)}});
    return nullptr;
  }
  if (cancelled()) {
    r.cancelled = true;
    r.error = ::t("common.cancelled");
    return nullptr;
  }

  if (u.tls) {
    mbedtls_ssl_config_defaults(&t->conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM,
                                MBEDTLS_SSL_PRESET_DEFAULT);
    mbedtls_ssl_conf_authmode(&t->conf, MBEDTLS_SSL_VERIFY_REQUIRED);  // nunca sin verificar
    mbedtls_ssl_conf_ca_chain(&t->conf, &t->ca, nullptr);
    mbedtls_ssl_conf_rng(&t->conf, mbedtls_ctr_drbg_random, &t->drbg);
    mbedtls_ssl_conf_read_timeout(&t->conf, (uint32_t)kSliceMs);
    if ((rc = mbedtls_ssl_setup(&t->ssl, &t->conf)) != 0 ||
        (rc = mbedtls_ssl_set_hostname(&t->ssl, u.host.c_str())) != 0) {
      r.error = ::t("net.tls_config", {{"error", mbed_err(rc)}});
      return nullptr;
    }
    mbedtls_ssl_set_bio(&t->ssl, &t->net, mbedtls_net_send, mbedtls_net_recv, mbedtls_net_recv_timeout);
    while ((rc = mbedtls_ssl_handshake(&t->ssl)) != 0) {
      if (rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
      if (rc == MBEDTLS_ERR_SSL_TIMEOUT && !cancelled() && now_ms() < deadline) continue;
      uint32_t flags = mbedtls_ssl_get_verify_result(&t->ssl);
      r.error = (flags && flags != (uint32_t)-1) ? verify_problem(flags) : ::t("net.handshake", {{"error", mbed_err(rc)}});
      return nullptr;
    }
    t->version = mbedtls_ssl_get_version(&t->ssl);
    t->cipher = mbedtls_ssl_get_ciphersuite(&t->ssl);
  }
  return t;
}

// La conexión guardada por hilo (keep-alive). Cada hilo (cada chat) reusa la suya para el mismo servidor.
thread_local std::unique_ptr<Conn> g_conn;
thread_local std::string g_conn_key;  // "s host:port" o "p host:port" de la guardada

// `allow_reuse`: probar la conexión guardada. Si estaba colgada, deja `stale` en true y el envoltorio
// de abajo reintenta una vez con una conexión nueva.
HttpsResult http_request_impl(const std::string& method, const std::string& url,
                              const std::vector<std::string>& headers, const std::string& body,
                              const HttpOptions& opt, bool allow_reuse, bool& stale) {
  stale = false;
  HttpsResult r;
  Url u;
  if (!parse_url(url, u)) {
    r.error = ::t("net.bad_url", {{"url", url}});
    return r;
  }
  double deadline = now_ms() + opt.timeout_ms;
  auto cancelled = [&] { return opt.cancel && opt.cancel->load(); };

  const bool keepalive = g_keep_alive && !opt.sink;  // las descargas grandes (sink) van con Connection: close
  const std::string key = (u.tls ? "s " : "p ") + u.host + ":" + u.port;
  int rc;

  std::unique_ptr<Conn> fresh;
  bool reused = false;
  if (keepalive && allow_reuse && g_conn && g_conn_key == key) {
    reused = true;
  } else {
    fresh = open_conn(u, deadline, opt.cancel, r);
    if (!fresh) return r;
  }
  Conn& t = reused ? *g_conn : *fresh;
  if (t.tls) {
    r.tls_version = t.version;
    r.cipher = t.cipher;
  }
  // Suelta la conexión guardada (colgada, o el servidor la cerró): el próximo pedido abre una nueva.
  auto drop_conn = [&] {
    g_conn.reset();
    g_conn_key.clear();
  };

  // Pedido HTTP/1.1.
  std::string hostport = u.host;
  if ((u.tls && u.port != "443") || (!u.tls && u.port != "80")) hostport += ":" + u.port;
  // Nombre y versión, sin contacto (decidido 2026-12-09).
  std::string req = method + " " + u.path + " HTTP/1.1\r\nHost: " + hostport +
                    "\r\nUser-Agent: BiCHO/0.6\r\nAccept: */*\r\nConnection: " +
                    (keepalive ? "keep-alive" : "close") + "\r\n";
  for (const std::string& h : headers) req += h + "\r\n";
  if (!body.empty() || method == "POST") req += "Content-Length: " + std::to_string(body.size()) + "\r\n";
  req += "\r\n" + body;
  size_t sent = 0;
  while (sent < req.size()) {
    rc = t.write((const unsigned char*)req.data() + sent, req.size() - sent);
    if (rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
    if (rc < 0) {
      if (reused) {  // la conexión guardada estaba colgada: que el envoltorio reintente con una nueva
        drop_conn();
        stale = true;
        return r;
      }
      r.error = ::t("net.send", {{"error", mbed_err(rc)}});
      return r;
    }
    sent += (size_t)rc;
  }

  // Respuesta: hasta que el servidor cierra o llegó todo lo que anunció.
  std::string resp;
  unsigned char buf[8192];
  bool streaming = false;  // con `sink`: ya pasaron los encabezados de un 200, lo que llega es el archivo
  bool server_closed = false;  // el servidor cerró la conexión (no se puede reusar)
  int64_t streamed = 0;
  BodyEnd end;
  for (;;) {
    if (cancelled()) {
      r.cancelled = true;
      r.error = ::t("common.cancelled");
      return r;
    }
    if (now_ms() > deadline) {
      r.timed_out = true;
      r.error = ::t("net.timeout", {{"s", std::to_string(opt.timeout_ms / 1000)}});
      return r;
    }
    rc = t.read(buf, sizeof buf);
    if (rc == MBEDTLS_ERR_SSL_TIMEOUT || rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
    if (rc == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET) continue;  // TLS 1.3
    if (rc == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY || rc == 0) {
      server_closed = true;
      break;
    }
    if (rc < 0) {
      if (resp.empty() && !streaming) {
        if (reused) {  // la guardada estaba colgada: reintentar con una nueva
          drop_conn();
          stale = true;
          return r;
        }
        r.error = ::t("net.no_reply", {{"error", mbed_err(rc)}});
        return r;
      }
      server_closed = true;
      break;  // algunos servidores cortan sin close_notify
    }
    if (streaming) {
      deadline = now_ms() + opt.timeout_ms;
      if (!opt.sink((const char*)buf, (size_t)rc, r.length)) {
        r.cancelled = true;
        r.error = ::t("common.cancelled");
        return r;
      }
      streamed += rc;
      if (r.length >= 0 && streamed >= r.length) break;
      continue;
    }
    resp.append((const char*)buf, (size_t)rc);
    // The time counts from the last data that arrived: a big answer on a slow PC keeps going.
    deadline = now_ms() + opt.timeout_ms;
    if (opt.sink && !streaming) {
      size_t he = resp.find("\r\n\r\n");
      if (he != std::string::npos && resp.compare(0, 5, "HTTP/") == 0) {
        std::string head = resp.substr(0, he);
        int status = std::atoi(resp.c_str() + resp.find(' ') + 1);
        std::string cl = header_value(head, "Content-Length");
        r.length = cl.empty() ? -1 : std::atoll(cl.c_str());
        if (status == 200) {
          if (lower_ascii(header_value(head, "Transfer-Encoding")).find("chunked") != std::string::npos) {
            r.error = "chunked download";
            return r;
          }
          r.status = status;
          r.ok = true;
          streaming = true;
          deadline = now_ms() + opt.timeout_ms;
          std::string rest = resp.substr(he + 4);
          resp.clear();
          streamed = (int64_t)rest.size();
          if (!rest.empty() && !opt.sink(rest.data(), rest.size(), r.length)) {
            r.cancelled = true;
            r.error = ::t("common.cancelled");
            return r;
          }
          if (r.length >= 0 && streamed >= r.length) break;
          continue;
        }
      }
    }
    if (resp.size() > opt.max_body + 16384) break;
    if (end.check(resp)) break;
  }

  if (streaming) {
    if (u.tls) mbedtls_ssl_close_notify(&t.ssl);
    return r;
  }
  // "HTTP/1.1 401 Unauthorized"
  if (resp.compare(0, 5, "HTTP/") != 0) {
    r.error = ::t("net.not_http");
    return r;
  }
  size_t sp = resp.find(' ');
  r.status = std::atoi(resp.c_str() + sp + 1);
  size_t hdr_end = resp.find("\r\n\r\n");
  bool conn_close = false;
  if (hdr_end != std::string::npos) {
    std::string head = resp.substr(0, hdr_end), raw = resp.substr(hdr_end + 4);
    r.retry_after = std::atoi(header_value(head, "Retry-After").c_str());
    r.location = header_value(head, "Location");
    conn_close = lower_ascii(header_value(head, "Connection")).find("close") != std::string::npos;
    if (lower_ascii(header_value(head, "Transfer-Encoding")).find("chunked") != std::string::npos) {
      std::string out;
      http_dechunk(raw, out);
      raw = out;
    }
    r.body = raw.substr(0, opt.max_body);
  }
  r.ok = true;
  // Guardar la conexión para el próximo pedido, solo si la respuesta llegó entera y nadie la cierra.
  if (keepalive && !server_closed && !conn_close && end.check(resp)) {
    if (!reused) {
      g_conn = std::move(fresh);
      g_conn_key = key;
    }
  } else {
    if (t.tls) mbedtls_ssl_close_notify(&t.ssl);
    if (reused) drop_conn();
  }
  return r;
}

// La reusa cuando está prendido el keep-alive; si la conexión guardada estaba colgada, reintenta una
// vez con una nueva (es lo que marca `stale`).
HttpsResult http_request(const std::string& method, const std::string& url, const std::vector<std::string>& headers,
                         const std::string& body, const HttpOptions& opt) {
  bool stale = false;
  HttpsResult r = http_request_impl(method, url, headers, body, opt, true, stale);
  if (stale) r = http_request_impl(method, url, headers, body, opt, false, stale);
  return r;
}
