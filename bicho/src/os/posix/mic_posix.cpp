// El micrófono en Linux: ALSA, con libasound.so.2 cargada recién al grabar (dlopen): si no está, no
// hay micrófono y el resto del bicho anda igual. Un hilo lee de a 100 ms del dispositivo "default"
// (que en los escritorios de hoy es PulseAudio o PipeWire).
#include <dlfcn.h>

#include <algorithm>
#include <cstdlib>

#include "core/i18n.h"
#include "os/fs.h"
#include "os/mic.h"
#include "os/thread.h"

namespace {

typedef struct snd_pcm snd_pcm_t;
typedef int (*PcmOpen)(snd_pcm_t**, const char*, int, int);
typedef int (*PcmSetParams)(snd_pcm_t*, int, int, unsigned, unsigned, int, unsigned);
typedef long (*PcmReadi)(snd_pcm_t*, void*, unsigned long);
typedef int (*PcmRecover)(snd_pcm_t*, int, int);
typedef int (*PcmClose)(snd_pcm_t*);
typedef const char* (*StrError)(int);

struct Alsa {
  bool ok = false;
  PcmOpen open = nullptr;
  PcmSetParams set_params = nullptr;
  PcmReadi readi = nullptr;
  PcmRecover recover = nullptr;
  PcmClose close = nullptr;
  StrError strerror = nullptr;
};

const Alsa& alsa() {
  static Alsa a;
  static bool tried = false;
  if (tried) return a;
  tried = true;
  void* h = dlopen("libasound.so.2", RTLD_NOW | RTLD_LOCAL);
  if (!h) return a;
  a.open = (PcmOpen)dlsym(h, "snd_pcm_open");
  a.set_params = (PcmSetParams)dlsym(h, "snd_pcm_set_params");
  a.readi = (PcmReadi)dlsym(h, "snd_pcm_readi");
  a.recover = (PcmRecover)dlsym(h, "snd_pcm_recover");
  a.close = (PcmClose)dlsym(h, "snd_pcm_close");
  a.strerror = (StrError)dlsym(h, "snd_strerror");
  a.ok = a.open && a.set_params && a.readi && a.recover && a.close && a.strerror;
  return a;
}

constexpr int kCapture = 1, kS16LE = 2, kInterleaved = 3, kFrames = 1600;  // 100 ms

}  // namespace

struct Mic::Impl {
  snd_pcm_t* pcm = nullptr;
  Thread th;
  std::atomic<bool> run{false};
  std::atomic<int> level{0};
  Mutex m;
  std::vector<int16_t> data;
};

Mic::Mic() : p_(new Impl) {}
Mic::~Mic() {
  if (recording()) stop();
  delete p_;
}

bool Mic::recording() const { return p_->pcm != nullptr; }
float Mic::level() const { return p_->level / 1000.0f; }

// Una entrada de ALSA (/dev/snd/pcmC0D0c: la "c" es de captura) o, si no, PulseAudio / PipeWire andando:
// por ellos puede haber un micrófono Bluetooth que ALSA no muestra, así que ahí se supone que hay.
bool mic_present() {
  std::vector<DirEntry> snd;
  if (list_dir("/dev/snd", snd))
    for (const DirEntry& e : snd)
      if (e.name.compare(0, 4, "pcmC") == 0 && !e.name.empty() && e.name.back() == 'c') return true;
  const char* run = std::getenv("XDG_RUNTIME_DIR");
  if (!run || !*run) return false;
  std::string r = run;
  return file_info(r + "/pulse/native").exists || file_info(r + "/pipewire-0").exists;
}

bool Mic::start(std::string* err) {
  if (p_->pcm) return true;
  const Alsa& a = alsa();
  if (!a.ok) {
    if (err) *err = t("mic.no_alsa");
    return false;
  }
  int rc = a.open(&p_->pcm, "default", kCapture, 0);
  if (rc >= 0) rc = a.set_params(p_->pcm, kS16LE, kInterleaved, 1, 16000, 1, 200000);
  if (rc < 0) {
    if (p_->pcm) a.close(p_->pcm);
    p_->pcm = nullptr;
    if (err) *err = t("mic.cant_open") + " (" + a.strerror(rc) + ")";
    return false;
  }
  {
    Lock l(p_->m);
    p_->data.clear();
  }
  p_->level = 0;
  p_->run = true;
  Impl* p = p_;
  p_->th.start([p] {
    const Alsa& a = alsa();
    int16_t buf[kFrames];
    while (p->run) {
      long n = a.readi(p->pcm, buf, kFrames);
      if (n < 0) {
        if (a.recover(p->pcm, (int)n, 1) < 0) break;
        continue;
      }
      int peak = 0;
      for (long i = 0; i < n; ++i) peak = std::max(peak, std::abs((int)buf[i]));
      p->level = peak * 1000 / 32768;
      Lock l(p->m);
      p->data.insert(p->data.end(), buf, buf + n);
    }
  });
  return true;
}

std::vector<int16_t> Mic::stop() {
  std::vector<int16_t> out;
  if (!p_->pcm) return out;
  p_->run = false;
  p_->th.join();  // readi vuelve en 100 ms como mucho
  alsa().close(p_->pcm);
  p_->pcm = nullptr;
  p_->level = 0;
  Lock l(p_->m);
  out.swap(p_->data);
  return out;
}
