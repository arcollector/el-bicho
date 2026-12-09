#pragma once
// Hablar con un LLM: Ollama (local o en la red) o uno de internet. El de internet se reconoce por
// la clave: nvapi-… es NVIDIA, sk-ant-… Anthropic, sk-… OpenAI. NVIDIA y OpenAI hablan el mismo
// formato (/v1/chat/completions); Anthropic usa /v1/messages.
#include <atomic>
#include <string>
#include <vector>

struct Config;

enum class LlmKind { None, Ollama, Nvidia, OpenAI, Anthropic };

struct LlmConfig {
  LlmKind kind = LlmKind::None;
  std::string base;   // "http://localhost:11434" o "https://integrate.api.nvidia.com"
  std::string key;
  std::string model;  // vacío en Ollama = elegir uno de los instalados
  int timeout_ms = 120000;
};

// Sale de bicho.ini: [llm] modo, host, key y modelo (opcional, sin lugar en ajustes todavía).
LlmConfig llm_config(const Config& cfg, const std::string& model_override = "");
const char* llm_kind_name(LlmKind k);   // "Ollama", "NVIDIA", ...
LlmKind llm_kind_from_key(const std::string& key);

struct LlmMsg {
  std::string role;     // "system" | "user" | "assistant"
  std::string content;
};

struct LlmReply {
  bool ok = false;
  std::string text;      // la respuesta, sin <think>…</think>
  std::string error;     // en castellano, para mostrar en el chat
  std::string model;     // el que contestó
  int ms = 0;
  int tokens_in = 0, tokens_out = 0;  // si el servidor los informa
  bool cancelled = false;
};

struct LlmOptions {
  bool json = false;     // pedir solo JSON (Ollama format=json, OpenAI response_format)
  int max_tokens = 600;
  float temperature = 0.3f;
};

LlmReply llm_chat(LlmConfig& cfg, const std::vector<LlmMsg>& msgs, const LlmOptions& o,
                  const std::atomic<bool>* cancel = nullptr);

// Modelos disponibles (Ollama: los instalados; los otros: /v1/models). Para elegir y para "no responde".
bool llm_models(const LlmConfig& cfg, std::vector<std::string>& out, std::string* err, int timeout_ms = 8000);

// De los modelos de Ollama, el que se usa si no se eligió ninguno.
std::string ollama_pick_model(const std::vector<std::string>& names);
