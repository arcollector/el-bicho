#pragma once
// El micrófono: graba en mono, 16 kHz, 16 bits (lo que pide whisper), en otro hilo.
// Windows: waveIn (winmm.dll, desde XP, cargada a mano). Linux: ALSA (libasound.so.2, cargada al
// grabar: si no está, no hay micrófono y el resto anda igual).
#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

class Mic {
 public:
  Mic();
  ~Mic();
  Mic(const Mic&) = delete;
  Mic& operator=(const Mic&) = delete;
  bool start(std::string* err);   // empieza a grabar; false (con el motivo) si no hay micrófono
  std::vector<int16_t> stop();    // corta y devuelve lo grabado
  bool recording() const;
  float level() const;            // 0..1: el pico de lo último que entró (para mostrar que escucha)

  struct Impl;

 private:
  Impl* p_;
};

// Si hay dónde grabar, sin abrir nada (barato: se pregunta cada unos segundos, por si enchufan uno).
// Sin micrófono no se muestran sus botones ni se engancha el botón del mouse para hablar.
bool mic_present();

// El audio como .wav (PCM de 16 bits, mono), para bicho-whisper.
std::string wav_bytes(const std::vector<int16_t>& pcm, int rate = 16000);
