#include "llm/voice.h"

#include "core/i18n.h"
#include "core/json.h"
#include "core/strutil.h"
#include "net/https.h"
#include "os/fs.h"
#include "os/mic.h"
#include "os/process.h"

#ifdef _WIN32
#include <windows.h>
#endif

namespace {

const char* kBase = "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/";

bool cpu_has_avx2() {
#if defined(__i386__) || defined(__x86_64__)
  __builtin_cpu_init();
  return __builtin_cpu_supports("avx2") && __builtin_cpu_supports("fma");
#else
  return false;
#endif
}

#ifdef _WIN32
bool windows_is_64bit() {
#ifdef _WIN64
  return true;
#else
  typedef BOOL(WINAPI * IsWow64)(HANDLE, PBOOL);
  IsWow64 f = (IsWow64)(void*)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "IsWow64Process");
  BOOL wow = FALSE;
  return f && f(GetCurrentProcess(), &wow) && wow;
#endif
}
#endif

}  // namespace

const std::vector<VoiceModel>& voice_models() {
  static const std::vector<VoiceModel> m = {
      {"small", "ggml-small.bin", 466, true},
      {"medium", "ggml-medium.bin", 1500, false},
      {"large-v3", "ggml-large-v3.bin", 2900, false},
      {"large-v3-turbo", "ggml-large-v3-turbo.bin", 1600, false},
      {"large-v3-turbo-q5_0", "ggml-large-v3-turbo-q5_0.bin", 547, false},
  };
  return m;
}

const VoiceModel* voice_model(const std::string& id) {
  for (const VoiceModel& m : voice_models())
    if (id == m.id) return &m;
  return nullptr;
}

std::string voice_model_path(const std::string& data_dir, const VoiceModel& m) {
  return join_path(join_path(data_dir, "voice"), m.file);
}

bool voice_model_ready(const std::string& data_dir, const VoiceModel& m) {
  FileInfo fi = file_info(voice_model_path(data_dir, m));
  return fi.exists && !fi.is_dir && fi.size > 0;
}

bool voice_local_possible() {
#ifdef _WIN32
  return windows_is_64bit();
#else
  return true;
#endif
}

std::string voice_helper(std::string* why) {
#ifdef _WIN32
  if (!voice_local_possible()) {
    if (why) *why = t("voice.needs_64");
    return "";
  }
  const char* ext = ".exe";
#else
  const char* ext = "";
#endif
  std::string dir = exe_dir();
  std::string best = join_path(dir, std::string("bicho-whisper") + ext);
  std::string sse = join_path(dir, std::string("bicho-whisper-sse") + ext);
  if (cpu_has_avx2() && file_info(best).exists) return best;
  if (file_info(sse).exists) return sse;
  if (why) *why = t("voice.no_helper");
  return "";
}

bool voice_download(const std::string& data_dir, const VoiceModel& m, std::atomic<int64_t>* done,
                    std::atomic<int64_t>* total, const std::atomic<bool>* cancel, std::string* err) {
  std::string dst = voice_model_path(data_dir, m), part = dst + ".part";
  make_dirs(path_parent(dst));
  std::string url = std::string(kBase) + m.file;
  if (done) *done = 0;
  if (total) *total = (int64_t)m.mb * 1000000;
  for (int hop = 0; hop < 8; ++hop) {
    FileWriter fw;
    if (!fw.open(part)) {
      if (err) *err = t("common.write_failed", {{"path", part}});
      return false;
    }
    bool write_ok = true;
    HttpOptions o;
    o.timeout_ms = 60000;
    o.cancel = cancel;
    o.sink = [&](const char* d, size_t n, int64_t length) {
      if (total && length > 0) *total = length;
      if (!fw.write(d, n)) {
        write_ok = false;
        return false;
      }
      if (done) *done += (int64_t)n;
      return true;
    };
    HttpsResult r = http_request("GET", url, {}, "", o);
    fw.close();
    if (!write_ok) {
      remove_file(part);
      if (err) *err = t("common.write_failed", {{"path", part}});
      return false;
    }
    if (r.cancelled || (cancel && *cancel)) {
      remove_file(part);
      if (err) *err = t("common.cancelled");
      return false;
    }
    if (r.status >= 300 && r.status < 400 && !r.location.empty()) {
      if (r.location[0] == '/') {  // relativa: mismo servidor
        size_t host_end = url.find('/', url.find("://") + 3);
        url = url.substr(0, host_end) + r.location;
      } else {
        url = r.location;
      }
      if (done) *done = 0;
      continue;
    }
    if (!r.ok || r.status != 200) {
      remove_file(part);
      if (err) *err = !r.error.empty() ? r.error : t("voice.download_failed", {{"status", std::to_string(r.status)}});
      return false;
    }
    int64_t got = file_info(part).size;
    if (r.length >= 0 && got != r.length) {
      remove_file(part);
      if (err) *err = t("voice.download_cut");
      return false;
    }
    if (!rename_file(part, dst)) {
      remove_file(part);
      if (err) *err = t("common.write_failed", {{"path", dst}});
      return false;
    }
    return true;
  }
  remove_file(part);
  if (err) *err = t("voice.download_failed", {{"status", "redirect"}});
  return false;
}

bool voice_transcribe(const std::string& model_path, const std::vector<int16_t>& pcm, const std::string& lang, std::string* text,
                      std::string* err, const std::atomic<bool>* cancel) {
  std::string why;
  std::string helper = voice_helper(&why);
  if (helper.empty()) {
    if (err) *err = why;
    return false;
  }
  std::string wav = join_path(temp_dir(), "bicho-voice.wav");
  if (!write_file_atomic(wav, wav_bytes(pcm))) {
    if (err) *err = t("common.write_failed", {{"path", wav}});
    return false;
  }
  std::string out;
  bool ok = run_capture(helper, {model_path, wav, lang.empty() ? "auto" : lang}, out, 10 * 60 * 1000, cancel);
  remove_file(wav);
  if (!ok) {
    if (err) *err = t("voice.failed", {{"error", trim(out)}});
    return false;
  }
  if (text) *text = trim(out);
  return true;
}

namespace {

std::string base64(const std::string& in) {
  static const char* k = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  out.reserve((in.size() + 2) / 3 * 4);
  size_t i = 0;
  for (; i + 2 < in.size(); i += 3) {
    unsigned v = (unsigned char)in[i] << 16 | (unsigned char)in[i + 1] << 8 | (unsigned char)in[i + 2];
    out += k[v >> 18 & 63];
    out += k[v >> 12 & 63];
    out += k[v >> 6 & 63];
    out += k[v & 63];
  }
  if (i < in.size()) {
    unsigned v = (unsigned char)in[i] << 16 | (i + 1 < in.size() ? (unsigned char)in[i + 1] << 8 : 0);
    out += k[v >> 18 & 63];
    out += k[v >> 12 & 63];
    out += i + 1 < in.size() ? k[v >> 6 & 63] : '=';
    out += '=';
  }
  return out;
}

}  // namespace

std::string voice_google_model(const std::vector<std::string>& models) {
  for (const std::string& m : models)
    if (m.find("flash") != std::string::npos && m.find("lite") == std::string::npos && m.find("image") == std::string::npos &&
        m.find("tts") == std::string::npos && m.find("live") == std::string::npos)
      return m;
  return "gemini-3.5-flash";
}

bool voice_transcribe_google(const std::string& key, const std::string& model, const std::vector<int16_t>& pcm,
                             const std::string& lang, const std::string& names, std::string* text, std::string* err,
                             const std::atomic<bool>* cancel) {
  // Todo en inglés: es para el modelo.
  std::string ask =
      "Transcribe this voice recording exactly as spoken, in the language it is spoken in (" +
      (lang.empty() || lang == "auto" ? std::string("most likely Rioplatense Spanish, maybe English")
                                      : "language code: " + lang) +
      "). It is a person talking to a music assistant: asking to play songs, albums or bands, or asking about them. "
      "Keep band, album and song names as they are written in their original language. Output only the "
      "transcription, with no quotes and no comments. If nothing is said, output nothing.";
  if (!names.empty()) ask += "\nArtists in the user's music collection (spell them like this if they are said): " + names;
  Json part_text = Json::object();
  part_text.set("text", Json(ask));
  Json inline_data = Json::object();
  inline_data.set("mime_type", Json(std::string("audio/wav")));
  inline_data.set("data", Json(base64(wav_bytes(pcm))));
  Json part_audio = Json::object();
  part_audio.set("inline_data", inline_data);
  Json parts = Json::array();
  parts.push(part_text);
  parts.push(part_audio);
  Json content = Json::object();
  content.set("parts", parts);
  Json contents = Json::array();
  contents.push(content);
  HttpOptions o;
  o.max_body = 1 << 20;
  o.timeout_ms = 60000;
  o.cancel = cancel;
  // Sin "pensar" (minimal): tarda un par de segundos en vez de 20, y transcribe igual de bien. Hay
  // modelos que no lo aceptan: ahí con "low". Y si el modelo está saturado (503) o se acabó la cuota
  // del minuto (429), otra vez con el lite.
  std::string m = model, level = "minimal";
  Json j;
  for (int attempt = 0;; ++attempt) {
    Json think = Json::object();
    think.set("thinkingLevel", Json(level));
    Json gen = Json::object();
    gen.set("temperature", Json(0.0));
    gen.set("thinkingConfig", think);
    Json body = Json::object();
    body.set("contents", contents);
    body.set("generationConfig", gen);
    std::string url = "https://generativelanguage.googleapis.com/v1beta/models/" + m + ":generateContent";
    HttpsResult r = http_request("POST", url, {"x-goog-api-key: " + key, "Content-Type: application/json"}, body.dump(), o);
    if (cancel && *cancel) return false;
    if (!r.ok) {
      if (err) *err = t("voice.failed", {{"error", r.error}});
      return false;
    }
    j = Json();
    if (!Json::parse(r.body, j)) {
      if (err) *err = t("voice.failed", {{"error", "HTTP " + std::to_string(r.status)}});
      return false;
    }
    if (r.status == 200) break;
    std::string msg = j["error"]["message"].str();
    if (err) *err = t("voice.failed", {{"error", "Google " + std::to_string(r.status) + (msg.empty() ? "" : ": " + msg)}});
    if (attempt >= 2) return false;
    if (r.status == 400 && level == "minimal" && msg.find("hinking") != std::string::npos) {
      level = "low";
    } else if ((r.status == 503 || r.status == 429) && m != "gemini-flash-lite-latest") {
      m = "gemini-flash-lite-latest";
      level = "minimal";
    } else {
      return false;
    }
  }
  std::string out;
  const Json& ps = j["candidates"][size_t(0)]["content"]["parts"];
  for (size_t i = 0; i < ps.size(); ++i) out += ps[i]["text"].str();
  if (text) *text = trim(out);
  return true;
}
