#pragma once
// Hablar con un LLM: Ollama (local o en la red) o uno de internet. El de internet se reconoce por
// la clave: nvapi-… es NVIDIA, sk-ant-… Anthropic, sk-… OpenAI. NVIDIA y OpenAI hablan el mismo
// formato (/v1/chat/completions); Anthropic usa /v1/messages.
#include <atomic>
#include <string>
#include <utility>
#include <vector>

#include "core/json.h"

struct Config;

enum class LlmKind { None, Ollama, Nvidia, OpenAI, Anthropic, DeepSeek, Google, OpenRouter };

struct LlmConfig {
  LlmKind kind = LlmKind::None;
  std::string base;   // "http://localhost:11434" o "https://integrate.api.nvidia.com"
  std::string key;
  std::string model;  // vacío en Ollama = elegir uno de los instalados
  int timeout_ms = 120000;
};

// La conexión para un modelo elegido ("ollama:qwen3-4b:latest", "nvidia:meta/llama-3.3-70b-instruct").
// Vacío = el de bicho.ini; si ahí tampoco hay: Ollama si tiene url, si no NVIDIA si tiene clave.
// Sin nada configurado devuelve kind None (búsqueda directa).
LlmConfig llm_config(const Config& cfg, const std::string& choice = "");
// Directo, sin bicho.ini (bicho-cli --host / --key): para Ollama `where` es la url, si no la clave.
LlmConfig llm_make(LlmKind kind, const std::string& where, const std::string& model);
const char* llm_kind_name(LlmKind k);   // "Ollama", "NVIDIA", ...
const char* llm_kind_id(LlmKind k);     // "ollama", "nvidia", ... (el prefijo de la elección)
LlmKind llm_kind_from_key(const std::string& key);

// Nombre corto para mostrar: "qwen3-4b:latest" → "qwen3" y "4B"; "meta/llama-3.3-70b-instruct" →
// "llama3.3" y "70B". `size_hint` es el tamaño que informa Ollama ("4.0B") si el nombre no lo dice.
void model_display(const std::string& id, const std::string& size_hint, std::string& name, std::string& size);

// Miles de millones de parámetros a partir del tamaño corto: "4B" → 4, "E4B" → 4, "1.5B" → 1.5,
// "8X7B" → 56. 0 si no se sabe.
float model_billions(const std::string& size);

// Debajo de este tamaño el modelo se equivoca seguido: la ventana lo avisa.
constexpr float kSmallModelB = 8.0f;

// "ollama · qwen3 4B": lo que va debajo de cada respuesta.
std::string model_label(const LlmConfig& c, const std::string& size_hint = "");

// Una herramienta que el LLM pide usar: nombre y argumentos (un objeto JSON).
struct LlmToolCall {
  std::string id;    // para devolverle el resultado (Ollama no lo manda: se inventa uno)
  std::string name;
  Json args;
  Json extra;        // Google: extra_content (la firma de lo que pensó), se le devuelve tal cual
};

struct LlmMsg {
  std::string role;     // "system" | "user" | "assistant" | "tool"
  std::string content;
  std::vector<LlmToolCall> calls;  // assistant: las herramientas que pidió
  std::string call_id, tool_name;  // tool: a qué pedido contesta

  LlmMsg() = default;
  LlmMsg(std::string r, std::string c) : role(std::move(r)), content(std::move(c)) {}
  // El pedido de herramientas del LLM, para devolvérselo con los resultados.
  static LlmMsg assistant_calls(const std::string& text, const std::vector<LlmToolCall>& calls) {
    LlmMsg m("assistant", text);
    m.calls = calls;
    return m;
  }
  static LlmMsg tool_result(const LlmToolCall& c, const std::string& out) {
    LlmMsg m("tool", out);
    m.call_id = c.id;
    m.tool_name = c.name;
    return m;
  }
};

struct LlmReply {
  bool ok = false;
  std::string text;      // la respuesta, sin <think>…</think>
  std::vector<LlmToolCall> calls;  // herramientas que pide usar (ok con texto vacío)
  std::string error;     // en castellano, para mostrar en el chat
  std::string model;     // el que contestó
  int ms = 0;
  int tokens_in = 0, tokens_out = 0;  // si el servidor los informa
  double gen_ms = 0;                  // generando la respuesta (Ollama: eval_duration; si no, = ms)
  bool empty = false;    // contestó bien pero sin nada (ni texto ni herramientas)
  bool cancelled = false;
  bool hiccup = false;   // falló por un tropiezo (conexión cortada, servidor ocupado): vale la pena repetir
};

struct LlmOptions {
  bool json = false;     // pedir solo JSON (Ollama format=json, OpenAI response_format)
  int max_tokens = 600;
  float temperature = 0.3f;
  // Herramientas que puede pedir, en el formato de OpenAI: [{"type":"function","function":{name,
  // description, parameters}}]. Para Anthropic se traducen.
  const Json* tools = nullptr;
};

LlmReply llm_chat(LlmConfig& cfg, const std::vector<LlmMsg>& msgs, const LlmOptions& o,
                  const std::atomic<bool>* cancel = nullptr);

// Modelos disponibles (Ollama: los instalados; los otros: /v1/models). Para elegir y para "no responde".
// `sizes` (opcional): el tamaño que informa Ollama de cada uno ("4.0B"), vacío en los otros.
bool llm_models(const LlmConfig& cfg, std::vector<std::string>& out, std::string* err, int timeout_ms = 8000,
                std::vector<std::string>* sizes = nullptr);

// De los modelos de Ollama, el que se usa si no se eligió ninguno.
std::string ollama_pick_model(const std::vector<std::string>& names);
// Los que no sirven para charlar (embeddings, código, imágenes): no van al selector.
bool ollama_is_chat_model(const std::string& name);
