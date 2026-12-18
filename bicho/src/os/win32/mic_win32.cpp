// El micrófono en Windows: waveIn de winmm.dll (está desde Windows 95), cargada a mano para que el
// .exe no la importe. Cuatro buffers de 100 ms que un hilo vacía y vuelve a encolar.
#include <windows.h>
#include <mmsystem.h>

#include <cstdlib>

#include "core/i18n.h"
#include "os/mic.h"
#include "os/thread.h"

namespace {

typedef MMRESULT(WINAPI* InOpen)(LPHWAVEIN, UINT, LPCWAVEFORMATEX, DWORD_PTR, DWORD_PTR, DWORD);
typedef MMRESULT(WINAPI* InHdr)(HWAVEIN, LPWAVEHDR, UINT);
typedef MMRESULT(WINAPI* InSimple)(HWAVEIN);
typedef UINT(WINAPI* InNum)(void);

struct WinMM {
  bool ok = false;
  InOpen open = nullptr;
  InHdr prepare = nullptr, unprepare = nullptr, add = nullptr;
  InSimple start = nullptr, stop = nullptr, reset = nullptr, close = nullptr;
  InNum num = nullptr;
};

const WinMM& winmm() {
  static WinMM w;
  static bool tried = false;
  if (tried) return w;
  tried = true;
  HMODULE m = LoadLibraryW(L"winmm.dll");
  if (!m) return w;
  w.open = (InOpen)(void*)GetProcAddress(m, "waveInOpen");
  w.prepare = (InHdr)(void*)GetProcAddress(m, "waveInPrepareHeader");
  w.unprepare = (InHdr)(void*)GetProcAddress(m, "waveInUnprepareHeader");
  w.add = (InHdr)(void*)GetProcAddress(m, "waveInAddBuffer");
  w.start = (InSimple)(void*)GetProcAddress(m, "waveInStart");
  w.stop = (InSimple)(void*)GetProcAddress(m, "waveInStop");
  w.reset = (InSimple)(void*)GetProcAddress(m, "waveInReset");
  w.close = (InSimple)(void*)GetProcAddress(m, "waveInClose");
  w.num = (InNum)(void*)GetProcAddress(m, "waveInGetNumDevs");
  w.ok = w.open && w.prepare && w.unprepare && w.add && w.start && w.stop && w.reset && w.close && w.num;
  return w;
}

constexpr int kBufs = 4, kBufBytes = 3200;  // 100 ms cada uno

}  // namespace

struct Mic::Impl {
  HWAVEIN h = nullptr;
  WAVEHDR hdr[kBufs];
  char mem[kBufs][kBufBytes];
  int next = 0;
  Thread th;
  std::atomic<bool> run{false};
  std::atomic<int> level{0};  // pico, en milésimos
  Mutex m;
  std::vector<int16_t> data;

  // Pasa a `data` los buffers que ya se llenaron, en orden, y los vuelve a encolar si `requeue`.
  void drain(bool requeue) {
    const WinMM& w = winmm();
    while (hdr[next].dwFlags & WHDR_DONE) {
      WAVEHDR& b = hdr[next];
      const int16_t* s = (const int16_t*)b.lpData;
      size_t n = b.dwBytesRecorded / 2;
      int peak = 0;
      for (size_t i = 0; i < n; ++i) peak = (std::max)(peak, std::abs((int)s[i]));
      level = peak * 1000 / 32768;
      {
        Lock l(m);
        data.insert(data.end(), s, s + n);
      }
      b.dwFlags &= ~WHDR_DONE;
      b.dwBytesRecorded = 0;
      if (requeue) w.add(h, &b, sizeof b);
      next = (next + 1) % kBufs;
    }
  }
};

Mic::Mic() : p_(new Impl) {}
Mic::~Mic() {
  if (recording()) stop();
  delete p_;
}

bool Mic::recording() const { return p_->h != nullptr; }
float Mic::level() const { return p_->level / 1000.0f; }

bool mic_present() {
  const WinMM& w = winmm();
  return w.ok && w.num() > 0;
}

bool Mic::start(std::string* err) {
  if (p_->h) return true;
  const WinMM& w = winmm();
  if (!w.ok || w.num() == 0) {
    if (err) *err = t("mic.none");
    return false;
  }
  WAVEFORMATEX f{};
  f.wFormatTag = WAVE_FORMAT_PCM;
  f.nChannels = 1;
  f.nSamplesPerSec = 16000;
  f.wBitsPerSample = 16;
  f.nBlockAlign = 2;
  f.nAvgBytesPerSec = 32000;
  if (w.open(&p_->h, WAVE_MAPPER, &f, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
    p_->h = nullptr;
    if (err) *err = t("mic.cant_open");
    return false;
  }
  {
    Lock l(p_->m);
    p_->data.clear();
  }
  p_->next = 0;
  p_->level = 0;
  for (int i = 0; i < kBufs; ++i) {
    WAVEHDR& b = p_->hdr[i];
    ZeroMemory(&b, sizeof b);
    b.lpData = p_->mem[i];
    b.dwBufferLength = kBufBytes;
    w.prepare(p_->h, &b, sizeof b);
    w.add(p_->h, &b, sizeof b);
  }
  w.start(p_->h);
  p_->run = true;
  Impl* p = p_;
  p_->th.start([p] {
    while (p->run) {
      p->drain(true);
      sleep_ms(15);
    }
  });
  return true;
}

std::vector<int16_t> Mic::stop() {
  std::vector<int16_t> out;
  if (!p_->h) return out;
  const WinMM& w = winmm();
  p_->run = false;
  p_->th.join();
  w.stop(p_->h);
  w.reset(p_->h);  // devuelve los buffers a medio llenar, marcados como listos
  p_->drain(false);
  for (int i = 0; i < kBufs; ++i) w.unprepare(p_->h, &p_->hdr[i], sizeof(WAVEHDR));
  w.close(p_->h);
  p_->h = nullptr;
  p_->level = 0;
  Lock l(p_->m);
  out.swap(p_->data);
  return out;
}
