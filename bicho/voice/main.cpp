// bicho-whisper: turns a .wav (16-bit PCM, mono, 16 kHz) into text with whisper.cpp. The bicho runs it
// after recording the microphone; it is a separate program so that bicho.exe stays a 32-bit XP program
// and this one can be 64-bit (the big models don't fit in 32 bits).
//
//   bicho-whisper <model.bin> <audio.wav> [language|auto] [prompt]
//
// stdout: the text, UTF-8. stderr: what went wrong. Exit code 0 when it worked.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "whisper.h"

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#endif

namespace {

FILE* open_utf8(const std::string& path) {
#ifdef _WIN32
  int n = MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
  std::wstring w(n > 0 ? n : 1, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, &w[0], n);
  return _wfopen(w.c_str(), L"rb");
#else
  return std::fopen(path.c_str(), "rb");
#endif
}

uint32_t le32(const unsigned char* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }
uint16_t le16(const unsigned char* p) { return (uint16_t)(p[0] | (p[1] << 8)); }

// RIFF/WAVE with 16-bit PCM, mono, 16 kHz (what the bicho records).
bool read_wav(const std::string& path, std::vector<float>& out, std::string& err) {
  FILE* f = open_utf8(path);
  if (!f) {
    err = "can't open " + path;
    return false;
  }
  std::vector<unsigned char> b;
  unsigned char buf[65536];
  size_t n;
  while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) b.insert(b.end(), buf, buf + n);
  std::fclose(f);
  if (b.size() < 12 || std::memcmp(b.data(), "RIFF", 4) != 0 || std::memcmp(b.data() + 8, "WAVE", 4) != 0) {
    err = "not a WAV file";
    return false;
  }
  bool fmt_ok = false;
  size_t p = 12;
  while (p + 8 <= b.size()) {
    uint32_t size = le32(&b[p + 4]);
    const unsigned char* d = &b[p + 8];
    size_t avail = std::min<size_t>(size, b.size() - p - 8);
    if (std::memcmp(&b[p], "fmt ", 4) == 0 && avail >= 16) {
      fmt_ok = le16(d) == 1 && le16(d + 2) == 1 && le32(d + 4) == 16000 && le16(d + 14) == 16;
      if (!fmt_ok) {
        err = "the WAV must be 16-bit PCM, mono, 16000 Hz";
        return false;
      }
    } else if (std::memcmp(&b[p], "data", 4) == 0 && fmt_ok) {
      out.resize(avail / 2);
      for (size_t i = 0; i < out.size(); ++i) out[i] = (int16_t)le16(d + 2 * i) / 32768.0f;
      return true;
    }
    p += 8 + size + (size & 1);
  }
  err = "the WAV has no audio";
  return false;
}

// whisper.cpp reads the model through this (so paths with accents work on Windows).
size_t loader_read(void* ctx, void* out, size_t n) { return std::fread(out, 1, n, (FILE*)ctx); }
bool loader_eof(void* ctx) { return std::feof((FILE*)ctx) != 0; }
void loader_close(void* ctx) { std::fclose((FILE*)ctx); }

void quiet_log(enum ggml_log_level, const char*, void*) {}

}  // namespace

int main(int argc, char** argv) {
  std::vector<std::string> args;
#ifdef _WIN32
  // The paths come in UTF-16: argv would lose what isn't in the ANSI code page.
  int wargc = 0;
  LPWSTR* wargv = CommandLineToArgvW(GetCommandLineW(), &wargc);
  for (int i = 0; i < wargc; ++i) {
    int n = WideCharToMultiByte(CP_UTF8, 0, wargv[i], -1, nullptr, 0, nullptr, nullptr);
    std::string s(n > 0 ? n - 1 : 0, '\0');
    if (n > 1) WideCharToMultiByte(CP_UTF8, 0, wargv[i], -1, &s[0], n, nullptr, nullptr);
    args.push_back(s);
  }
  LocalFree(wargv);
  _setmode(_fileno(stdout), _O_BINARY);
#else
  for (int i = 0; i < argc; ++i) args.push_back(argv[i]);
#endif
  (void)argc;
  (void)argv;
  if (args.size() < 3) {
    std::fprintf(stderr, "usage: bicho-whisper <model.bin> <audio.wav> [language|auto] [prompt]\n");
    return 2;
  }
  std::string lang = args.size() > 3 ? args[3] : "auto";
  std::string prompt = args.size() > 4 ? args[4] : "";

  std::vector<float> pcm;
  std::string err;
  if (!read_wav(args[2], pcm, err)) {
    std::fprintf(stderr, "%s\n", err.c_str());
    return 1;
  }
  whisper_log_set(quiet_log, nullptr);
  FILE* mf = open_utf8(args[1]);
  if (!mf) {
    std::fprintf(stderr, "can't open the model %s\n", args[1].c_str());
    return 1;
  }
  whisper_model_loader loader{mf, loader_read, loader_eof, loader_close};
  whisper_context_params cp = whisper_context_default_params();
  cp.use_gpu = false;
  whisper_context* ctx = whisper_init_with_params(&loader, cp);
  if (!ctx) {
    std::fprintf(stderr, "the model could not be loaded (damaged or incomplete file?)\n");
    return 1;
  }

  whisper_full_params wp = whisper_full_default_params(WHISPER_SAMPLING_GREEDY);
  unsigned hw = std::thread::hardware_concurrency();
  wp.n_threads = (int)std::max(1u, std::min(8u, hw ? hw : 4u));
  wp.language = lang.c_str();
  wp.translate = false;
  wp.no_context = true;
  wp.no_timestamps = true;
  wp.print_progress = false;
  wp.print_realtime = false;
  wp.print_special = false;
  wp.print_timestamps = false;
  wp.suppress_blank = true;
  if (!prompt.empty()) wp.initial_prompt = prompt.c_str();
  // Whisper procesa siempre ventanas de 30 s: con un pedido corto, se achica la ventana al largo del
  // audio (50 por segundo, con margen). Es varias veces más rápido.
  const char* full = std::getenv("BICHO_WHISPER_FULL");
  if (!(full && *full) && pcm.size() < 30 * 16000) wp.audio_ctx = (int)(pcm.size() / 16000.0 * 50) + 128;
  if (whisper_full(ctx, wp, pcm.data(), (int)pcm.size()) != 0) {
    std::fprintf(stderr, "whisper could not transcribe the audio\n");
    whisper_free(ctx);
    return 1;
  }
  std::string text;
  for (int i = 0; i < whisper_full_n_segments(ctx); ++i) text += whisper_full_get_segment_text(ctx, i);
  size_t a = text.find_first_not_of(" \t\r\n"), z = text.find_last_not_of(" \t\r\n");
  text = a == std::string::npos ? "" : text.substr(a, z - a + 1);
  std::fwrite(text.data(), 1, text.size(), stdout);
  whisper_free(ctx);
  return 0;
}
