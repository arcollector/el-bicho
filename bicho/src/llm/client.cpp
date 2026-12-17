#include "llm/client.h"

#include <chrono>

#include "core/config.h"
#include "core/json.h"
#include "core/i18n.h"
#include "core/strutil.h"
#include "net/https.h"
#include "os/thread.h"
#include <set>

namespace {

double now_ms() {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

std::string strip_slash(std::string s) {
  while (!s.empty() && s.back() == '/') s.pop_back();
  return s;
}

// Los modelos que "piensan" (qwen3, deepseek) pueden mandar <think>…</think> antes de la respuesta.
std::string strip_think(const std::string& s) {
  std::string out = s;
  for (;;) {
    size_t a = out.find("<think>");
    if (a == std::string::npos) break;
    size_t b = out.find("</think>", a);
    if (b == std::string::npos) {
      out.erase(a);
      break;
    }
    out.erase(a, b + 8 - a);
  }
  return trim(out);
}

// El mensaje de error que mandó el servidor, venga como venga.
std::string server_message(const std::string& body) {
  Json j;
  if (!Json::parse(body, j)) return trim(body.substr(0, 200));
  if (j["error"].is_string()) return j["error"].str();
  if (j["error"]["message"].is_string()) return j["error"]["message"].str();
  if (j["detail"].is_string()) return j["detail"].str();
  if (j["message"].is_string()) return j["message"].str();
  return trim(body.substr(0, 200));
}

std::string http_problem(const HttpsResult& r, const LlmConfig& c) {
  std::string who = llm_kind_name(c.kind);
  std::string msg = server_message(r.body);
  // Sin saldo: OpenAI manda 429 con insufficient_quota; DeepSeek, 402 "Insufficient Balance".
  std::string low = lower_ascii(r.body);
  if (r.status == 402 || low.find("insufficient_quota") != std::string::npos ||
      low.find("insufficient balance") != std::string::npos)
    return t("llm.no_credit", {{"who", who}, {"status", std::to_string(r.status)}});
  switch (r.status) {
    case 401:
    case 403: return t("llm.bad_key", {{"who", who}, {"status", std::to_string(r.status)}});
    case 404:
      if (c.kind == LlmKind::Ollama) return t("llm.ollama_no_model", {{"model", c.model}, {"message", msg}});
      return t("llm.unknown_model", {{"who", who}, {"model", c.model}});
    case 429: return t("llm.too_many", {{"who", who}});
    default: break;
  }
  if (r.status >= 500) return t("llm.server_failed", {{"who", who}, {"status", std::to_string(r.status)}, {"message", msg}});
  return t("llm.http_status", {{"who", who}, {"status", std::to_string(r.status)}, {"message", msg}});
}

std::vector<std::string> auth_headers(const LlmConfig& c) {
  std::vector<std::string> h = {"Content-Type: application/json"};
  if (c.kind == LlmKind::Anthropic) {
    h.push_back("x-api-key: " + c.key);
    h.push_back("anthropic-version: 2023-06-01");
  } else if (!c.key.empty()) {
    h.push_back("Authorization: Bearer " + c.key);
  }
  return h;
}

// Los modelos que no aceptan otra temperatura (los que razonan de OpenAI): se aprende con el primer
// 400 y no se vuelve a mandar, así cada vuelta no paga un pedido fallido.
Mutex g_temp_mu;
std::set<std::string> g_no_temp;  // "base modelo"
bool temp_allowed(const LlmConfig& c) {
  Lock l(g_temp_mu);
  return !g_no_temp.count(c.base + " " + c.model);
}
void temp_refused(const LlmConfig& c) {
  Lock l(g_temp_mu);
  g_no_temp.insert(c.base + " " + c.model);
}

// "/models", "/chat/completions": todos cuelgan de /v1 menos Google, que ya lo trae en la base.
std::string api_url(const LlmConfig& c, const char* path) {
  return c.base + (c.kind == LlmKind::Google ? "" : "/v1") + path;
}

}  // namespace

const char* llm_kind_name(LlmKind k) {
  switch (k) {
    case LlmKind::Ollama: return "Ollama";
    case LlmKind::Nvidia: return "NVIDIA";
    case LlmKind::OpenAI: return "OpenAI";
    case LlmKind::Anthropic: return "Anthropic";
    case LlmKind::DeepSeek: return "DeepSeek";
    case LlmKind::Google: return "Google AI";
    case LlmKind::OpenRouter: return "OpenRouter";
    default: return "LLM";
  }
}

LlmKind llm_kind_from_key(const std::string& key) {
  if (starts_with(key, "nvapi-")) return LlmKind::Nvidia;
  if (starts_with(key, "AIza") || starts_with(key, "AQ.")) return LlmKind::Google;  // la vieja y la nueva
  if (starts_with(key, "sk-ant-")) return LlmKind::Anthropic;
  if (starts_with(key, "sk-or-")) return LlmKind::OpenRouter;
  if (starts_with(key, "sk-")) return LlmKind::OpenAI;
  return LlmKind::None;
}

const char* llm_kind_id(LlmKind k) {
  switch (k) {
    case LlmKind::Ollama: return "ollama";
    case LlmKind::Nvidia: return "nvidia";
    case LlmKind::OpenAI: return "openai";
    case LlmKind::Anthropic: return "anthropic";
    case LlmKind::DeepSeek: return "deepseek";
    case LlmKind::Google: return "google";
    case LlmKind::OpenRouter: return "openrouter";
    default: return "";
  }
}

LlmConfig llm_make(LlmKind kind, const std::string& where, const std::string& model) {
  LlmConfig c;
  c.kind = kind;
  c.model = model;
  switch (kind) {
    case LlmKind::Ollama:
      c.base = strip_slash(where);
      break;
    case LlmKind::Nvidia:
      c.key = where;
      c.base = "https://integrate.api.nvidia.com";
      if (c.model.empty()) c.model = "nvidia/nemotron-3.5-lightning-30b-a3b";
      break;
    case LlmKind::OpenAI:
      c.key = where;
      c.base = "https://api.openai.com";
      if (c.model.empty()) c.model = "gpt-4.1-mini";
      break;
    case LlmKind::Anthropic:
      c.key = where;
      c.base = "https://api.anthropic.com";
      if (c.model.empty()) c.model = "claude-haiku-5-5";
      break;
    case LlmKind::DeepSeek:
      c.key = where;
      c.base = "https://api.deepseek.com";
      if (c.model.empty()) c.model = "deepseek-flash";
      break;
    case LlmKind::Google:
      // La puerta "estilo OpenAI" de Gemini: sin el /v1 (ver api_url).
      c.key = where;
      c.base = "https://generativelanguage.googleapis.com/v1beta/openai";
      if (c.model.empty()) c.model = "gemini-3.1-flash-lite";
      break;
    case LlmKind::OpenRouter:
      // Muchos proveedores detrás de una sola clave, estilo OpenAI.
      c.key = where;
      c.base = "https://openrouter.ai/api";
      if (c.model.empty()) c.model = "nvidia/nemotron-3.5-lightning:free";
      break;
    default:
      break;
  }
  if (where.empty()) c.kind = LlmKind::None;
  return c;
}

LlmConfig llm_config(const Config& cfg, const std::string& choice_in) {
  std::string choice = choice_in.empty() ? cfg.llm_choice : choice_in;
  if (choice == "none") return LlmConfig();  // "búsqueda directa": sin LLM, a propósito
  if (starts_with(choice, "ollama:")) return llm_make(LlmKind::Ollama, cfg.ollama_url, choice.substr(7));
  // Los de internet: "<id>:<modelo>"; sin modelo, el primero de su lista. En automático, el local
  // primero y después el primero que tenga clave, en este orden.
  struct Net {
    LlmKind kind;
    const std::string& key;
    const std::vector<std::string>& models;
  };
  const Net nets[] = {{LlmKind::Nvidia, cfg.nvidia_key, cfg.nvidia_models},
                      {LlmKind::DeepSeek, cfg.deepseek_key, cfg.deepseek_models},
                      {LlmKind::Google, cfg.google_key, cfg.google_models},
                      {LlmKind::OpenAI, cfg.openai_key, cfg.openai_models},
                      {LlmKind::OpenRouter, cfg.openrouter_key, cfg.openrouter_models}};
  for (const Net& n : nets) {
    std::string prefix = std::string(llm_kind_id(n.kind)) + ":";
    if (!starts_with(choice, prefix)) continue;
    std::string m = choice.substr(prefix.size());
    if (m.empty() && !n.models.empty()) m = n.models[0];
    return llm_make(n.kind, n.key, m);
  }
  if (!cfg.ollama_url.empty()) return llm_make(LlmKind::Ollama, cfg.ollama_url, "");
  for (const Net& n : nets)
    if (!n.key.empty()) return llm_make(n.kind, n.key, n.models.empty() ? "" : n.models[0]);
  return LlmConfig();
}

void model_display(const std::string& id, const std::string& size_hint, std::string& name, std::string& size) {
  std::string s = id;
  size_t slash = s.rfind('/');
  if (slash != std::string::npos) s = s.substr(slash + 1);  // "meta/llama-3.3-70b-instruct"
  std::string tag;
  size_t colon = s.find(':');
  if (colon != std::string::npos) {
    tag = s.substr(colon + 1);
    s = s.substr(0, colon);
  }
  // Un pedazo como "4b", "70B", "1.5b", "e4b" o "8x7b" es el tamaño.
  auto is_size = [](const std::string& t) {
    std::string l = lower_ascii(t);
    if (l.size() < 2 || l.back() != 'b') return false;
    size_t i = l[0] == 'e' ? 1 : 0;
    bool digit = false;
    for (; i + 1 < l.size(); ++i) {
      char c = l[i];
      if (c >= '0' && c <= '9') digit = true;
      else if (c != '.' && c != 'x') return false;
    }
    return digit;
  };
  static const char* kNoise[] = {"instruct", "it", "chat", "latest", "preview", "hf"};
  std::vector<std::string> keep;
  size.clear();
  for (const std::string& t : split(s, '-')) {
    if (t.empty()) continue;
    if (size.empty() && is_size(t)) {
      size = t;
      continue;
    }
    bool noise = false;
    for (const char* n : kNoise) noise = noise || lower_ascii(t) == n;
    if (!noise) keep.push_back(t);
  }
  if (size.empty()) {
    for (const std::string& t : split(tag, '-'))
      if (is_size(t)) {
        size = t;
        break;
      }
  }
  if (size.empty() && !size_hint.empty()) {
    size = size_hint;  // "4.0B" → "4B"
    size_t dot = size.find(".0");
    if (dot != std::string::npos && dot + 2 < size.size() && (size[dot + 2] < '0' || size[dot + 2] > '9'))
      size.erase(dot, 2);
  }
  for (char& c : size)
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');  // "e4b" → "E4B"
  // "llama-3.3" → "llama3.3": la versión pegada al nombre, como lo escribe todo el mundo.
  name.clear();
  for (size_t i = 0; i < keep.size(); ++i) {
    bool glue = i > 0 && !keep[i].empty() && keep[i][0] >= '0' && keep[i][0] <= '9' && !keep[i - 1].empty() &&
                !(keep[i - 1].back() >= '0' && keep[i - 1].back() <= '9');
    name += (i == 0 || glue ? "" : "-") + keep[i];
  }
  if (name.empty()) name = s;
}

std::string model_label(const LlmConfig& c, const std::string& size_hint) {
  if (c.kind == LlmKind::None) return "";
  std::string name, size;
  model_display(c.model, size_hint, name, size);
  return std::string(llm_kind_id(c.kind)) + " \xC2\xB7 " + name + (size.empty() ? "" : " " + size);
}

bool ollama_is_chat_model(const std::string& name) {
  std::string l = lower_ascii(name);
  return l.find("embed") == std::string::npos && l.find("bge") == std::string::npos &&
         l.find("coder") == std::string::npos && l.find("image") == std::string::npos &&
         l.find("-vl") == std::string::npos && l.find("vision") == std::string::npos;
}

std::string ollama_pick_model(const std::vector<std::string>& names) {
  std::string best;
  int best_score = -1;
  for (const std::string& n : names) {
    std::string l = lower_ascii(n);
    if (!ollama_is_chat_model(n)) continue;
    int s = 1;
    if (l.find("qwen3") != std::string::npos) s = 30;
    else if (l.find("qwen") != std::string::npos) s = 20;
    else if (l.find("llama3") != std::string::npos) s = 15;
    else if (l.find("gemma") != std::string::npos) s = 10;
    if (s > best_score) {
      best_score = s;
      best = n;
    }
  }
  return best;
}

bool llm_models(const LlmConfig& c, std::vector<std::string>& out, std::string* err, int timeout_ms,
                std::vector<std::string>* sizes) {
  out.clear();
  if (sizes) sizes->clear();
  if (c.kind == LlmKind::None) {
    if (err) *err = t("llm.none");
    return false;
  }
  HttpOptions o;
  o.max_body = 4 << 20;  // la de OpenRouter ronda 1 MB (cientos de modelos con su descripción)
  o.timeout_ms = timeout_ms;
  // Google: su propia puerta (no la "estilo OpenAI"), que dice qué sabe hacer cada modelo.
  bool google = c.kind == LlmKind::Google;
  std::string url = c.kind == LlmKind::Ollama ? c.base + "/api/tags"
                    : google ? "https://generativelanguage.googleapis.com/v1beta/models?pageSize=1000"
                             : api_url(c, "/models");
  std::vector<std::string> headers = auth_headers(c);
  if (google) headers = {"x-goog-api-key: " + c.key};
  HttpsResult r = http_request("GET", url, headers, "", o);
  if (!r.ok) {
    if (err) *err = t("llm.no_answer", {{"who", llm_kind_name(c.kind)}, {"error", r.error}});
    return false;
  }
  if (r.status != 200) {
    if (err) *err = http_problem(r, c);
    return false;
  }
  Json j;
  if (!Json::parse(r.body, j)) {
    if (err) *err = t("llm.odd_reply", {{"url", url}});
    return false;
  }
  const Json& list = c.kind == LlmKind::Ollama || google ? j["models"] : j["data"];
  for (size_t i = 0; i < list.size(); ++i) {
    const Json& m = list[i];
    if (google) {
      // "generateContent" lo tienen también los de voz, imagen y música; "createCachedContent", solo
      // los de texto para charlar (flash, pro, lite).
      const Json& how = m["supportedGenerationMethods"];
      bool chat = false;
      for (size_t k = 0; k < how.size(); ++k)
        if (how[k].str() == "createCachedContent") chat = true;
      std::string id = m["name"].str();
      if (id.compare(0, 7, "models/") == 0) id = id.substr(7);  // "models/gemini-..."
      if (chat) {
        out.push_back(id);
        if (sizes) sizes->push_back("");
      }
    } else if (c.kind == LlmKind::Ollama) {
      // Los de solo "embedding" no contestan.
      const Json& caps = m["capabilities"];
      bool chat = caps.size() == 0;
      for (size_t k = 0; k < caps.size(); ++k)
        if (caps[k].str() == "completion") chat = true;
      if (chat) {
        out.push_back(m["name"].str());
        if (sizes) sizes->push_back(m["details"]["parameter_size"].str());
      }
    } else {
      if (c.kind == LlmKind::OpenRouter) {
        // OpenRouter dice qué acepta cada uno: el bicho necesita herramientas y que conteste texto.
        const Json& params = m["supported_parameters"];
        const Json& outs = m["architecture"]["output_modalities"];
        bool tools = false, text_only = outs.size() > 0;
        for (size_t k = 0; k < params.size(); ++k) tools = tools || params[k].str() == "tools";
        for (size_t k = 0; k < outs.size(); ++k) text_only = text_only && outs[k].str() == "text";
        if (!tools || !text_only) continue;
      }
      out.push_back(m["id"].str());
      if (sizes) sizes->push_back("");
    }
  }
  return true;
}

namespace {

// Los mensajes en el formato de cada proveedor, con las herramientas pedidas y sus resultados.
// Anthropic lleva el "system" aparte (va a `system`).
Json messages_json(LlmKind kind, const std::vector<LlmMsg>& msgs, std::string& system) {
  Json arr = Json::array();
  for (size_t i = 0; i < msgs.size(); ++i) {
    const LlmMsg& m = msgs[i];
    if (kind == LlmKind::Anthropic) {
      if (m.role == "system") {
        system += (system.empty() ? "" : "\n\n") + m.content;
        continue;
      }
      if (m.role == "tool") {
        // Los resultados seguidos van juntos, en un mensaje del usuario.
        Json blocks = Json::array();
        for (; i < msgs.size() && msgs[i].role == "tool"; ++i) {
          Json b = Json::object();
          b.set("type", "tool_result");
          b.set("tool_use_id", msgs[i].call_id);
          b.set("content", msgs[i].content);
          blocks.push(b);
        }
        --i;
        Json jm = Json::object();
        jm.set("role", "user");
        jm.set("content", blocks);
        arr.push(jm);
        continue;
      }
      if (m.role == "assistant" && !m.calls.empty()) {
        Json blocks = Json::array();
        if (!m.content.empty()) {
          Json b = Json::object();
          b.set("type", "text");
          b.set("text", m.content);
          blocks.push(b);
        }
        for (const LlmToolCall& c : m.calls) {
          Json b = Json::object();
          b.set("type", "tool_use");
          b.set("id", c.id);
          b.set("name", c.name);
          b.set("input", c.args.is_object() ? c.args : Json::object());
          blocks.push(b);
        }
        Json jm = Json::object();
        jm.set("role", "assistant");
        jm.set("content", blocks);
        arr.push(jm);
        continue;
      }
    }
    Json jm = Json::object();
    jm.set("role", m.role);
    jm.set("content", m.content);
    if (m.role == "assistant" && !m.calls.empty()) {
      Json tc = Json::array();
      for (const LlmToolCall& c : m.calls) {
        Json f = Json::object();
        f.set("name", c.name);
        Json args = c.args.is_object() ? c.args : Json::object();
        // Ollama quiere el objeto; OpenAI y NVIDIA, el JSON como texto.
        if (kind == LlmKind::Ollama) f.set("arguments", args);
        else f.set("arguments", args.dump());
        Json t = Json::object();
        if (kind != LlmKind::Ollama) {
          t.set("id", c.id);
          t.set("type", "function");
        }
        t.set("function", f);
        if (kind == LlmKind::Google) {
          // Gemini 3 quiere de vuelta la firma de cada llamada; si se perdió (un chat viejo), el pase que ellos documentan.
          Json ex = c.extra;
          if (!ex.is_object()) {
            Json g = Json::object();
            g.set("thought_signature", "skip_thought_signature_validator");
            ex = Json::object();
            ex.set("google", g);
          }
          t.set("extra_content", ex);
        }
        tc.push(t);
      }
      jm.set("tool_calls", tc);
    }
    if (m.role == "tool") {
      if (kind == LlmKind::Ollama) jm.set("tool_name", m.tool_name);
      else jm.set("tool_call_id", m.call_id);
    }
    arr.push(jm);
  }
  return arr;
}

// Las herramientas en el formato de Anthropic: {name, description, input_schema}.
Json anthropic_tools(const Json& tools) {
  Json out = Json::array();
  for (size_t i = 0; i < tools.size(); ++i) {
    const Json& f = tools[i]["function"];
    Json t = Json::object();
    t.set("name", f["name"].str());
    t.set("description", f["description"].str());
    t.set("input_schema", f["parameters"]);
    out.push(t);
  }
  return out;
}

}  // namespace

LlmReply llm_chat(LlmConfig& c, const std::vector<LlmMsg>& msgs, const LlmOptions& o, const std::atomic<bool>* cancel) {
  LlmReply rep;
  double t0 = now_ms();
  if (c.kind == LlmKind::None) {
    rep.error = t("llm.none");
    return rep;
  }
  if (c.kind == LlmKind::Ollama && c.model.empty()) {
    std::vector<std::string> names;
    std::string err;
    if (!llm_models(c, names, &err)) {
      rep.error = err;
      return rep;
    }
    c.model = ollama_pick_model(names);
    if (c.model.empty()) {
      rep.error = t("llm.ollama_empty");
      return rep;
    }
  }

  Json body = Json::object();
  body.set("model", c.model);
  std::string url;
  bool think_off = c.kind == LlmKind::Ollama;
  bool temp_ok = temp_allowed(c);  // los que razonan de OpenAI (gpt-5, o3) solo aceptan la de siempre
  for (int attempt = 0; attempt < 3; ++attempt) {
    body = Json::object();
    body.set("model", c.model);
    std::string system;
    body.set("messages", messages_json(c.kind, msgs, system));
    if (o.tools && o.tools->size()) body.set("tools", c.kind == LlmKind::Anthropic ? anthropic_tools(*o.tools) : *o.tools);
    switch (c.kind) {
      case LlmKind::Ollama: {
        url = c.base + "/api/chat";
        body.set("stream", false);
        if (think_off) body.set("think", false);
        if (o.json) body.set("format", "json");
        Json opt = Json::object();
        opt.set("temperature", (double)o.temperature);
        opt.set("num_predict", o.max_tokens);
        opt.set("num_ctx", 8192);
        body.set("options", opt);
        body.set("keep_alive", "30m");
        break;
      }
      case LlmKind::Anthropic:
        url = c.base + "/v1/messages";
        if (!system.empty()) body.set("system", system);
        body.set("max_tokens", o.max_tokens);
        body.set("temperature", (double)o.temperature);
        break;
      default:
        url = api_url(c, "/chat/completions");
        // OpenAI cambió el nombre del tope (los nuevos no aceptan max_tokens; los viejos entienden los dos).
        body.set(c.kind == LlmKind::OpenAI ? "max_completion_tokens" : "max_tokens", o.max_tokens);
        if (temp_ok) body.set("temperature", (double)o.temperature);
        if (o.json && c.kind == LlmKind::OpenAI) {
          Json rf = Json::object();
          rf.set("type", "json_object");
          body.set("response_format", rf);
        }
        break;
    }

    HttpOptions ho;
    ho.max_body = 1 << 20;
    ho.timeout_ms = c.timeout_ms;
    ho.cancel = cancel;
    HttpsResult r = http_request("POST", url, auth_headers(c), body.dump(), ho);
    rep.ms = (int)(now_ms() - t0);
    rep.model = c.model;
    if (r.cancelled) {
      rep.cancelled = true;
      rep.error = t("common.cancelled");
      return rep;
    }
    if (!r.ok) {
      rep.error = t("llm.no_answer", {{"who", llm_kind_name(c.kind)}, {"error", r.error}});
      // Enseguida: se cortó. Tras una espera larga, no: serían dos. Ollama apagado tampoco mejora.
      rep.hiccup = c.kind != LlmKind::Ollama && rep.ms < 10000;
      return rep;
    }
    // Ollama viejo, o un modelo que no entiende think=false / enable_thinking: se reintenta sin.
    if (r.status == 400 && think_off &&
        (lower_ascii(r.body).find("think") != std::string::npos || lower_ascii(r.body).find("template") != std::string::npos)) {
      think_off = false;
      continue;
    }
    if (r.status == 400 && temp_ok && c.kind != LlmKind::Ollama && lower_ascii(r.body).find("temperature") != std::string::npos) {
      temp_ok = false;
      temp_refused(c);
      continue;
    }
    if (r.status != 200) {
      rep.error = http_problem(r, c);
      rep.hiccup = c.kind != LlmKind::Ollama && r.status >= 500 && rep.ms < 10000;
      return rep;
    }
    Json j;
    if (!Json::parse(r.body, j)) {
      rep.error = t("llm.not_json", {{"who", llm_kind_name(c.kind)}});
      return rep;
    }
    std::string text;
    if (c.kind == LlmKind::Ollama) {
      text = j["message"]["content"].str();
      rep.tokens_in = j["prompt_eval_count"].integer();
      rep.tokens_out = j["eval_count"].integer();
    } else if (j.has("usage")) {
      const Json& u = j["usage"];
      rep.tokens_in = u.has("prompt_tokens") ? u["prompt_tokens"].integer() : u["input_tokens"].integer();
      rep.tokens_out = u.has("completion_tokens") ? u["completion_tokens"].integer() : u["output_tokens"].integer();
    }
    // Tiempo generando (para los tok/s): Ollama lo informa sin contar la carga ni el prompt; los otros,
    // lo que tardó el pedido entero.
    rep.gen_ms = c.kind == LlmKind::Ollama && j.has("eval_duration") ? j["eval_duration"].num() / 1e6 : rep.ms;
    // Las herramientas que pide. Los argumentos llegan como objeto (Ollama, Anthropic) o como texto
    // con JSON adentro (OpenAI, NVIDIA).
    auto args_of = [](const Json& a) {
      Json out;
      if (a.is_object()) return a;
      if (!Json::parse_loose(a.str(), out) || !out.is_object()) out = Json::object();
      return out;
    };
    if (c.kind == LlmKind::Anthropic) {
      const Json& blocks = j["content"];
      for (size_t i = 0; i < blocks.size(); ++i) {
        const Json& b = blocks[i];
        if (b["type"].str() == "text") text += b["text"].str();
        else if (b["type"].str() == "tool_use") rep.calls.push_back({b["id"].str(), b["name"].str(), args_of(b["input"]), Json()});
      }
    } else {
      const Json& msg = c.kind == LlmKind::Ollama ? j["message"] : j["choices"][0]["message"];
      if (c.kind != LlmKind::Ollama) text = msg["content"].str();
      const Json& tc = msg["tool_calls"];
      for (size_t i = 0; i < tc.size(); ++i) {
        std::string id = tc[i]["id"].str();
        if (id.empty()) id = "call_" + std::to_string(i);
        rep.calls.push_back({id, tc[i]["function"]["name"].str(), args_of(tc[i]["function"]["arguments"]),
                             tc[i]["extra_content"]});
      }
    }
    rep.text = strip_think(text);
    rep.ok = !rep.text.empty() || !rep.calls.empty();
    if (!rep.ok) {
      rep.empty = true;
      rep.error = t("llm.empty", {{"who", llm_kind_name(c.kind)}});
    }
    return rep;
  }
  rep.error = t("llm.failed", {{"who", llm_kind_name(c.kind)}});
  return rep;
}

float model_billions(const std::string& size) {
  // A mano y no con atof: no depende del locale ("1,5").
  auto num = [](const std::string& s) {
    float v = 0, frac = 0;
    bool any = false;
    for (char c : s) {
      if (c >= '0' && c <= '9') {
        any = true;
        if (frac > 0) {
          v += (c - '0') * frac;
          frac /= 10;
        } else {
          v = v * 10 + (c - '0');
        }
      } else if (c == '.' && frac == 0) {
        frac = 0.1f;
      } else {
        return 0.0f;
      }
    }
    return any ? v : 0.0f;
  };
  std::string s = lower_ascii(size);
  if (s.empty() || s.back() != 'b') return 0;
  s.pop_back();
  if (!s.empty() && s[0] == 'e') s.erase(0, 1);
  size_t x = s.find('x');
  if (x != std::string::npos) return num(s.substr(0, x)) * num(s.substr(x + 1));
  return num(s);
}
