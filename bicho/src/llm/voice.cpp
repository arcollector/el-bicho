#include "llm/voice.h"

#include "core/i18n.h"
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
      {"tiny", "ggml-tiny.bin", 75, false},
      {"base", "ggml-base.bin", 142, false},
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

std::string voice_helper(std::string* why) {
#ifdef _WIN32
  if (!windows_is_64bit()) {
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
                      std::string* err) {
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
  bool ok = run_capture(helper, {model_path, wav, lang.empty() ? "auto" : lang}, out, 10 * 60 * 1000);
  remove_file(wav);
  if (!ok) {
    if (err) *err = t("voice.failed", {{"error", trim(out)}});
    return false;
  }
  if (text) *text = trim(out);
  return true;
}
