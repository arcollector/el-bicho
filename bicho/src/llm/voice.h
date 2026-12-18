#pragma once
// Voz a texto, local, como OpenClaw: los modelos de whisper.cpp se bajan una vez (de Hugging Face) a
// <datos>/voice, y bicho-whisper (un programa aparte, ver voice/main.cpp) pasa el audio a texto.
#include <atomic>
#include <cstdint>
#include <atomic>
#include <string>
#include <vector>

struct VoiceModel {
  const char* id;    // "small" (lo que va en [voice] model del ini)
  const char* file;  // "ggml-small.bin"
  int mb;            // lo que pesa el archivo
  bool recommended;
};
const std::vector<VoiceModel>& voice_models();
const VoiceModel* voice_model(const std::string& id);

std::string voice_model_path(const std::string& data_dir, const VoiceModel& m);
bool voice_model_ready(const std::string& data_dir, const VoiceModel& m);

// El bicho-whisper que puede correr esta máquina (AVX2 o SSE), al lado del ejecutable. Vacío si no
// está o si no puede correr (Windows de 32 bits: bicho-whisper es de 64); `why` dice cuál.
std::string voice_helper(std::string* why = nullptr);

// Si en esta máquina puede correr whisper (no en Windows de 32 bits): si no, la voz va solo por Google
// y en ajustes no aparecen ni "whisper / google" ni los modelos.
bool voice_local_possible();

// Baja el modelo (a <archivo>.part y lo renombra al terminar). `done` y `total` van mostrando el avance.
bool voice_download(const std::string& data_dir, const VoiceModel& m, std::atomic<int64_t>* done,
                    std::atomic<int64_t>* total, const std::atomic<bool>* cancel, std::string* err);

// Audio grabado (mono, 16 kHz) → texto, tal cual lo devuelve whisper.
// `lang`: "es", "en"... o "auto" (adivina el idioma, pero tarda unas cuatro veces más).
bool voice_transcribe(const std::string& model_path, const std::vector<int16_t>& pcm, const std::string& lang, std::string* text,
                      std::string* err, const std::atomic<bool>* cancel = nullptr);

// Lo mismo, pero en la nube: el audio va a Gemini (Google), que entiende mucho mejor que whisper en
// una máquina sin placa de video. `names`: bandas de la colección, para que las escriba bien.
// `model`: de [google] models el primer "flash" que no sea "lite" (si no hay, gemini-3.5-flash).
std::string voice_google_model(const std::vector<std::string>& models);
bool voice_transcribe_google(const std::string& key, const std::string& model, const std::vector<int16_t>& pcm,
                             const std::string& lang, const std::string& names, std::string* text, std::string* err,
                             const std::atomic<bool>* cancel = nullptr);
