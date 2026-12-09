#include "llm/client.h"

#include <chrono>

#include "core/config.h"
#include "core/json.h"
#include "core/strutil.h"
#include "net/https.h"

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
  switch (r.status) {
    case 401:
    case 403: return who + " no acepta la clave (" + std::to_string(r.status) + "): revis\xC3\xA1 la clave en ajustes";
    case 404:
      if (c.kind == LlmKind::Ollama) return "Ollama no tiene el modelo " + c.model + ": " + msg;
      return who + " no conoce el modelo " + c.model + " (404)";
    case 429: return who + " dice que hiciste demasiados pedidos (429): esper\xC3\xA1 un rato";
    default: break;
  }
  if (r.status >= 500) return who + " fall\xC3\xB3 (" + std::to_string(r.status) + "): " + msg;
  return who + " contest\xC3\xB3 " + std::to_string(r.status) + ": " + msg;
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

}  // namespace

const char* llm_kind_name(LlmKind k) {
  switch (k) {
    case LlmKind::Ollama: return "Ollama";
    case LlmKind::Nvidia: return "NVIDIA";
    case LlmKind::OpenAI: return "OpenAI";
    case LlmKind::Anthropic: return "Anthropic";
    default: return "el LLM";
  }
}

LlmKind llm_kind_from_key(const std::string& key) {
  if (starts_with(key, "nvapi-")) return LlmKind::Nvidia;
  if (starts_with(key, "sk-ant-")) return LlmKind::Anthropic;
  if (starts_with(key, "sk-")) return LlmKind::OpenAI;
  return LlmKind::None;
}

LlmConfig llm_config(const Config& cfg, const std::string& model_override) {
  LlmConfig c;
  c.model = !model_override.empty() ? model_override : cfg.llm_model;
  if (cfg.llm == LLM_LOCAL) {
    if (cfg.llm_host.empty()) return c;  // sin LLM: búsqueda directa
    c.kind = LlmKind::Ollama;
    c.base = strip_slash(cfg.llm_host);
    return c;
  }
  c.key = cfg.llm_key;
  c.kind = llm_kind_from_key(cfg.llm_key);
  switch (c.kind) {
    case LlmKind::Nvidia:
      c.base = "https://integrate.api.nvidia.com";
      if (c.model.empty()) c.model = "meta/llama-3.3-70b-instruct";
      break;
    case LlmKind::OpenAI:
      c.base = "https://api.openai.com";
      if (c.model.empty()) c.model = "gpt-4.1-mini";
      break;
    case LlmKind::Anthropic:
      c.base = "https://api.anthropic.com";
      if (c.model.empty()) c.model = "claude-haiku-5-5";
      break;
    default:
      break;
  }
  return c;
}

std::string ollama_pick_model(const std::vector<std::string>& names) {
  std::string best;
  int best_score = -1;
  for (const std::string& n : names) {
    std::string l = lower_ascii(n);
    // Los que no sirven para charlar.
    if (l.find("embed") != std::string::npos || l.find("bge") != std::string::npos ||
        l.find("coder") != std::string::npos || l.find("image") != std::string::npos ||
        l.find("-vl") != std::string::npos || l.find("vision") != std::string::npos)
      continue;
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

bool llm_models(const LlmConfig& c, std::vector<std::string>& out, std::string* err, int timeout_ms) {
  out.clear();
  if (c.kind == LlmKind::None) {
    if (err) *err = "no hay LLM configurado";
    return false;
  }
  HttpOptions o;
  o.max_body = 1 << 20;
  o.timeout_ms = timeout_ms;
  std::string url = c.base + (c.kind == LlmKind::Ollama ? "/api/tags" : "/v1/models");
  HttpsResult r = http_request("GET", url, auth_headers(c), "", o);
  if (!r.ok) {
    if (err) *err = std::string(llm_kind_name(c.kind)) + " no responde: " + r.error;
    return false;
  }
  if (r.status != 200) {
    if (err) *err = http_problem(r, c);
    return false;
  }
  Json j;
  if (!Json::parse(r.body, j)) {
    if (err) *err = "respuesta rara de " + url;
    return false;
  }
  const Json& list = c.kind == LlmKind::Ollama ? j["models"] : j["data"];
  for (size_t i = 0; i < list.size(); ++i) {
    const Json& m = list[i];
    if (c.kind == LlmKind::Ollama) {
      // Los de solo "embedding" no contestan.
      const Json& caps = m["capabilities"];
      bool chat = caps.size() == 0;
      for (size_t k = 0; k < caps.size(); ++k)
        if (caps[k].str() == "completion") chat = true;
      if (chat) out.push_back(m["name"].str());
    } else {
      out.push_back(m["id"].str());
    }
  }
  return true;
}

LlmReply llm_chat(LlmConfig& c, const std::vector<LlmMsg>& msgs, const LlmOptions& o, const std::atomic<bool>* cancel) {
  LlmReply rep;
  double t0 = now_ms();
  if (c.kind == LlmKind::None) {
    rep.error = "no hay LLM configurado";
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
      rep.error = "Ollama no tiene ning\xC3\xBAn modelo para charlar: bajate uno (ollama pull qwen3:4b)";
      return rep;
    }
  }

  Json body = Json::object();
  body.set("model", c.model);
  std::string url;
  bool think_off = c.kind == LlmKind::Ollama;
  for (int attempt = 0; attempt < 2; ++attempt) {
    body = Json::object();
    body.set("model", c.model);
    Json arr = Json::array();
    std::string system;
    for (const LlmMsg& m : msgs) {
      if (c.kind == LlmKind::Anthropic && m.role == "system") {
        system += (system.empty() ? "" : "\n\n") + m.content;
        continue;
      }
      Json jm = Json::object();
      jm.set("role", m.role);
      jm.set("content", m.content);
      arr.push(jm);
    }
    body.set("messages", arr);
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
        url = c.base + "/v1/chat/completions";
        body.set("max_tokens", o.max_tokens);
        body.set("temperature", (double)o.temperature);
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
      rep.error = "cortado";
      return rep;
    }
    if (!r.ok) {
      rep.error = std::string(llm_kind_name(c.kind)) + " no responde: " + r.error;
      return rep;
    }
    // Ollama viejo o modelo sin "thinking": no entiende think=false. Se reintenta sin.
    if (r.status == 400 && think_off && lower_ascii(r.body).find("think") != std::string::npos) {
      think_off = false;
      continue;
    }
    if (r.status != 200) {
      rep.error = http_problem(r, c);
      return rep;
    }
    Json j;
    if (!Json::parse(r.body, j)) {
      rep.error = std::string(llm_kind_name(c.kind)) + " mand\xC3\xB3 algo que no es JSON";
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
    if (c.kind == LlmKind::Ollama) {}
    else if (c.kind == LlmKind::Anthropic) text = j["content"][0]["text"].str();
    else text = j["choices"][0]["message"]["content"].str();
    rep.text = strip_think(text);
    rep.ok = !rep.text.empty();
    if (!rep.ok) rep.error = std::string(llm_kind_name(c.kind)) + " contest\xC3\xB3 vac\xC3\xADo";
    return rep;
  }
  rep.error = "no pude hablar con " + std::string(llm_kind_name(c.kind));
  return rep;
}
