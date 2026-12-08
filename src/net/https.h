#pragma once
#include <string>
#include <vector>

// Resultado de un pedido HTTPS.
struct HttpsResult {
  bool ok = false;           // hubo respuesta HTTP (cualquier código)
  int status = 0;            // 200, 401, ...
  std::string tls_version;   // "TLSv1.3"
  std::string cipher;        // suite negociada
  std::string error;         // explicación en castellano si algo falló
  std::string body;          // cuerpo (recortado a `max_body`)
};

// Certificados raíz: los embebidos en el binario, o un cacert.pem externo si `ca_file` no está vacío
// (la opción ca_file= del ini, para actualizarlos sin recompilar).
void https_set_ca_file(const std::string& ca_file);

// Pedido HTTPS mínimo (fase 1: la prueba de conexión). El cliente completo, con POST y JSON, es de la fase 5.
HttpsResult https_request(const std::string& method, const std::string& url, const std::vector<std::string>& headers,
                          const std::string& body, size_t max_body = 4096, int timeout_ms = 15000);
