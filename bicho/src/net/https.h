#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// Resultado de un pedido HTTP(S).
struct HttpsResult {
  bool ok = false;           // hubo respuesta HTTP (cualquier código)
  int status = 0;            // 200, 401, ...
  std::string tls_version;   // "TLSv1.3" (vacío en http://)
  std::string cipher;        // suite negociada
  std::string error;         // explicación en castellano si algo falló
  std::string body;          // cuerpo, ya sin "chunked" (recortado a `max_body`)
  bool cancelled = false;
  bool timed_out = false;
  int retry_after = 0;       // segundos del encabezado Retry-After (429 / 503), 0 si no vino
  std::string location;      // el encabezado Location (redirecciones)
  int64_t length = -1;       // Content-Length (-1 si no vino)
};

struct HttpOptions {
  size_t max_body = 4096;
  int timeout_ms = 15000;                     // counted from the last data that arrived
  const std::atomic<bool>* cancel = nullptr;  // si pasa a true, se corta enseguida
  // Para bajar archivos grandes: si la respuesta es 200, el cuerpo va acá a medida que llega (no a
  // `body`), y `timeout_ms` cuenta desde lo último que llegó. Devolver false corta.
  std::function<bool(const char* data, size_t n, int64_t length)> sink;
};

// Certificados raíz: los embebidos en el binario, o un cacert.pem externo si `ca_file` no está vacío
// (la opción ca_file= del ini, para actualizarlos sin recompilar).
void https_set_ca_file(const std::string& ca_file);

// Feature flag ([network] keep_alive): reusar la conexión entre pedidos al mismo servidor (keep-alive).
// Apagado por defecto. Prendido, un pedido al LLM (que son 3-4 llamadas) no rehace el saludo TLS cada vez.
void https_set_keep_alive(bool on);

// Pedido HTTP/1.1 con Connection: close. https:// siempre verifica el certificado; http:// es para
// un LLM local o de la red (Ollama).
HttpsResult http_request(const std::string& method, const std::string& url, const std::vector<std::string>& headers,
                         const std::string& body, const HttpOptions& opt);

inline HttpsResult https_request(const std::string& method, const std::string& url,
                                 const std::vector<std::string>& headers, const std::string& body,
                                 size_t max_body = 4096, int timeout_ms = 15000) {
  HttpOptions o;
  o.max_body = max_body;
  o.timeout_ms = timeout_ms;
  return http_request(method, url, headers, body, o);
}

// Decodifica un cuerpo "Transfer-Encoding: chunked". Devuelve false si está cortado.
bool http_dechunk(const std::string& in, std::string& out);
