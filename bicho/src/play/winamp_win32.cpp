// Winamp 2.x/5.x por su API de mensajes (IPC). Todo existe desde Winamp 2.9 / 5.0 y en XP.
#include <windows.h>

#include "core/i18n.h"
#include "core/strutil.h"
#include "os/fs.h"
#include "os/process.h"
#include "os/win32/utf16.h"
#include "play/player.h"
#include "scan/library.h"

namespace {

// De wa_ipc.h (Winamp SDK).
constexpr WPARAM IPC_GETVERSION = 0;            // 0x5010 = 5.1, 0x2091 = 2.91
constexpr WPARAM IPC_PLAYFILE = 100;            // WM_COPYDATA: agrega un archivo o lista (char*)
constexpr WPARAM IPC_PLAYFILEW = 1100;          // ídem, wchar_t*
constexpr WPARAM IPC_DELETE = 101;              // vacía la lista
constexpr WPARAM IPC_STARTPLAY = 102;
constexpr WPARAM IPC_SETPLAYLISTPOS = 121;      // wparam: índice
constexpr WPARAM IPC_SETVOLUME = 122;           // wparam: 0..255; -666 lo pregunta
constexpr WPARAM IPC_ISPLAYING = 104;           // 1 sonando, 3 en pausa, 0 parado
constexpr WPARAM IPC_GETOUTPUTTIME = 105;       // wparam 0: posición en ms; 1: largo en segundos
constexpr WPARAM IPC_JUMPTOTIME = 106;          // wparam: ms; 0 bien, -1 no suena, 1 pasado el final
constexpr WPARAM IPC_GETLISTPOS = 125;
constexpr WPARAM IPC_GETINFO = 126;             // wparam 1: kbps del tema que suena
constexpr WPARAM IPC_GETLISTLENGTH = 124;
constexpr WPARAM IPC_GETWND = 260;             // wparam IPC_GETWND_PE (1): la ventana de la lista
constexpr WPARAM IPC_PE_DELETEINDEX = 104;      // a la ventana de la lista: borra ese renglón
constexpr WPARAM IPC_GETPLAYLISTFILE = 211;     // char* dentro del proceso de Winamp
constexpr WPARAM IPC_GETPLAYLISTFILEW = 214;    // wchar_t* (Winamp 5.13+)
constexpr WPARAM WINAMP_PLAY = 40045, WINAMP_PAUSE = 40046, WINAMP_STOP = 40047, WINAMP_NEXT = 40048,
                 WINAMP_PREV = 40044;

class Winamp : public Player {
 public:
  explicit Winamp(const std::string& exe) : exe_(exe) {}
  const char* name() const override { return "Winamp"; }

  bool open(const std::string& playlist, bool enqueue, std::string* err) override {
    // Abierto: la lista va por mensajes. Lanzar otro winamp.exe para que se la pase al primero
    // le roba el foco al bicho y queda colgado si Winamp tiene un cartel abierto.
    // Si no contesta, otro winamp.exe tampoco le llegaría: se apilan procesos colgados.
    if (HWND h = window()) {
      if (send_playlist(h, playlist, enqueue)) return true;
      if (err) *err = t("player.winamp_stuck");
      return false;
    }
    std::vector<std::string> args;
    if (enqueue) args.push_back("/ADD");
    args.push_back(playlist);
    std::string e;
    if (!spawn_process(exe_, args, &e)) {
      if (err) *err = t("player.not_found", {{"path", exe_}, {"error", e}});
      return false;
    }
    return true;
  }

  bool command(PlayerCmd c) override {
    HWND h = window();
    if (!h) return false;
    WPARAM id = 0;
    // El botón de pausa de Winamp va y viene, y su play, en pausa, arranca el tema de cero (un mix de
    // dos horas vuelve al principio). Seguir es la pausa otra vez; pausar algo ya pausado no hace nada.
    LRESULT st = ipc(h, 0, IPC_ISPLAYING);
    switch (c) {
      case PlayerCmd::Play: id = st == 3 ? WINAMP_PAUSE : st == 1 ? 0 : WINAMP_PLAY; break;
      case PlayerCmd::Pause: id = st == 1 ? WINAMP_PAUSE : 0; break;
      case PlayerCmd::Stop: id = WINAMP_STOP; break;
      case PlayerCmd::Next: id = WINAMP_NEXT; break;
      case PlayerCmd::Prev: id = WINAMP_PREV; break;
    }
    if (!id) return true;  // ya está como se pidió
    return PostMessageW(h, WM_COMMAND, id, 0) != 0;
  }

  NowPlaying status() override {
    NowPlaying np;
    HWND h = window();
    if (!h) return np;
    np.running = true;
    LRESULT st = ipc(h, 0, IPC_ISPLAYING);
    np.state = st == 1 ? NowPlaying::Playing : st == 3 ? NowPlaying::Paused : NowPlaying::Stopped;
    LRESULT pos = ipc(h, 0, IPC_GETOUTPUTTIME);
    LRESULT len = ipc(h, 1, IPC_GETOUTPUTTIME);
    np.pos_s = pos >= 0 && np.state != NowPlaying::Stopped ? (int)(pos / 1000) : -1;
    if (np.pos_s >= 0) np.pos_ms = (int)pos;
    np.len_s = len > 0 ? (int)len : -1;
    np.file = file_at(h, ipc(h, 0, IPC_GETLISTPOS));
    np.title = title_from_window(h);
    LRESULT vol = ipc(h, (WPARAM)-666, IPC_SETVOLUME);
    if (vol >= 0 && vol <= 255) np.volume = (int)((vol * 100 + 127) / 255);
    if (np.state != NowPlaying::Stopped) {
      LRESULT kbps = ipc(h, 1, IPC_GETINFO);
      if (kbps > 0 && kbps < 100000) np.kbps = (int)kbps;
    }
    return np;
  }

  bool set_volume(int pct) override {
    HWND h = window();
    if (!h) return false;
    pct = pct < 0 ? 0 : pct > 100 ? 100 : pct;
    return ipc(h, (WPARAM)((pct * 255 + 50) / 100), IPC_SETVOLUME) >= 0;
  }

  bool jump(int index) override {
    HWND h = window();
    if (!h || index < 0 || ipc(h, 0, IPC_GETLISTLENGTH) <= index) return false;
    ipc(h, (WPARAM)index, IPC_SETPLAYLISTPOS);
    // El botón play, no IPC_STARTPLAY: ese vuelve al primero de la lista.
    DWORD_PTR r = 0;
    return SendMessageTimeoutW(h, WM_COMMAND, WINAMP_PLAY, 0, SMTO_ABORTIFHUNG, 300, &r) != 0;
  }

  bool remove(const std::string& file) override {
    HWND h = window();
    if (!h || file.empty()) return false;
    const LRESULT n = ipc(h, 0, IPC_GETLISTLENGTH), cur = ipc(h, 0, IPC_GETLISTPOS);
    const std::string key = path_key(file);
    LRESULT at = cur >= 0 && cur < n && path_key(file_at(h, cur)) == key ? cur : -1;
    for (LRESULT i = 0; at < 0 && i < n; ++i)
      if (path_key(file_at(h, i)) == key) at = i;
    HWND pe = at >= 0 ? (HWND)ipc(h, 1, IPC_GETWND) : nullptr;
    if (!pe || pe == (HWND)(LRESULT)-1) return false;
    const LRESULT state = ipc(h, 0, IPC_ISPLAYING);
    DWORD_PTR r = 0;
    SendMessageTimeoutW(pe, WM_USER, IPC_PE_DELETEINDEX, (LPARAM)at, SMTO_ABORTIFHUNG, 300, &r);
    if (ipc(h, 0, IPC_GETLISTLENGTH) != n - 1) return false;
    if (at == cur && state != 0) {
      // Winamp sigue tocando el que ya no está: al que quedó en su lugar (o a parar, si era el último).
      if (state == 1 && at < n - 1) {
        jump((int)at);
      } else {
        command(PlayerCmd::Stop);
        if (at < n - 1) ipc(h, (WPARAM)at, IPC_SETPLAYLISTPOS);
      }
    }
    return true;
  }

  // De a uno hay que leerle a Winamp el nombre de cada renglón, y cada tanto uno viene mal: quedaban temas de
  // más. Así solo se lee el que suena.
  bool relist(const std::string& playlist, const std::vector<std::string>& files, const std::vector<bool>& out) override {
    HWND h = window();
    const LRESULT n = (LRESULT)files.size();
    if (!h || files.size() != out.size() || ipc(h, 0, IPC_GETLISTLENGTH) != n) return false;
    const LRESULT cur = ipc(h, 0, IPC_GETLISTPOS), state = ipc(h, 0, IPC_ISPLAYING);
    if (cur < 0 || cur >= n || state < 0) return false;
    bool same = false;
    for (int i = 0; i < 5 && !same; ++i) same = path_key(file_at(h, cur)) == path_key(files[(size_t)cur]);
    if (!same) return false;
    LRESULT at = 0, count = 0;  // el puesto nuevo del que suena, o del próximo que queda
    for (LRESULT i = 0; i < n; ++i)
      if (!out[(size_t)i]) {
        ++count;
        if (i < cur) ++at;
      }
    for (int i = 0; i < 2; ++i) {
      if (ipc(h, 0, IPC_DELETE) < 0) return false;
      if (count == 0 || (send_playlist(h, playlist, true) && ipc(h, 0, IPC_GETLISTLENGTH) == count)) break;
    }
    if (ipc(h, 0, IPC_GETLISTLENGTH) != count) return false;
    const bool stays = !out[(size_t)cur];
    if (!stays && state != 0 && (state != 1 || at >= count)) command(PlayerCmd::Stop);
    if (at < count) {
      if (!stays && state == 1) jump((int)at);
      else ipc(h, (WPARAM)at, IPC_SETPLAYLISTPOS);
    }
    return true;
  }

  bool seek(int sec) override {
    HWND h = window();
    if (!h || sec < 0) return false;
    return ipc(h, (WPARAM)sec * 1000, IPC_JUMPTOTIME) == 0;
  }

 private:
  HWND window() const { return FindWindowW(L"Winamp v1.x", nullptr); }

  // Reemplazar: vaciar, agregar la .m3u8 (Winamp la expande) y arrancar del primero.
  bool send_playlist(HWND h, const std::string& playlist, bool enqueue) {
    LRESULT ver = ipc(h, 0, IPC_GETVERSION);
    if (ver < 0) return false;
    if (!enqueue && ipc(h, 0, IPC_DELETE) < 0) return false;
    LRESULT before = enqueue ? ipc(h, 0, IPC_GETLISTLENGTH) : 0;
    COPYDATASTRUCT cd = {};
    std::wstring w = widen(playlist);
    std::string a;
    if (ver >= 0x5010) {  // IPC_PLAYFILEW desde Winamp 5.1
      cd.dwData = IPC_PLAYFILEW;
      cd.lpData = (void*)w.c_str();
      cd.cbData = (DWORD)((w.size() + 1) * sizeof(wchar_t));
    } else {
      int n = WideCharToMultiByte(CP_ACP, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
      a.assign(n > 0 ? (size_t)n : 1, '\0');
      if (n > 0) WideCharToMultiByte(CP_ACP, 0, w.c_str(), -1, &a[0], n, nullptr, nullptr);
      cd.dwData = IPC_PLAYFILE;
      cd.lpData = (void*)a.c_str();
      cd.cbData = (DWORD)a.size();
    }
    DWORD_PTR r = 0;
    if (!SendMessageTimeoutW(h, WM_COPYDATA, 0, (LPARAM)&cd, SMTO_ABORTIFHUNG, 3000, &r)) return false;
    // A veces Winamp no abre la lista: la agrega como si fuera un tema ("1. bicho") y se tilda queriendo
    // tocarla. Si pasó, se saca ese renglón y los temas van uno por uno.
    if (before >= 0 && ipc(h, 0, IPC_GETLISTLENGTH) == before + 1 && same_path(file_at(h, before), playlist)) {
      HWND pe = (HWND)ipc(h, 1, IPC_GETWND);
      DWORD_PTR ignored = 0;
      if (pe) SendMessageTimeoutW(pe, WM_USER, IPC_PE_DELETEINDEX, (LPARAM)before, SMTO_ABORTIFHUNG, 300, &ignored);
      if (!pe || ipc(h, 0, IPC_GETLISTLENGTH) != before) return false;
      if (!add_each(h, playlist)) return false;
    }
    if (!enqueue) {
      ipc(h, 0, IPC_SETPLAYLISTPOS);
      ipc(h, 0, IPC_STARTPLAY);
    }
    return true;
  }

  // Cada ruta de la .m3u8 (la escribió el bicho: un renglón por tema, los "#" son los datos).
  bool add_each(HWND h, const std::string& playlist) {
    std::string text;
    if (!read_file(playlist, text)) return false;
    size_t pos = 0;
    while (pos < text.size()) {
      size_t nl = text.find('\n', pos);
      std::string line = text.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
      pos = nl == std::string::npos ? text.size() : nl + 1;
      if (!line.empty() && line.back() == '\r') line.pop_back();
      if (line.empty() || line[0] == '#') continue;
      std::wstring w = widen(line);
      COPYDATASTRUCT cd = {};
      cd.dwData = IPC_PLAYFILEW;
      cd.lpData = (void*)w.c_str();
      cd.cbData = (DWORD)((w.size() + 1) * sizeof(wchar_t));
      DWORD_PTR r = 0;
      if (!SendMessageTimeoutW(h, WM_COPYDATA, 0, (LPARAM)&cd, SMTO_ABORTIFHUNG, 3000, &r)) return false;
    }
    return true;
  }

  // Por el nombre: cuando pasó, Winamp mostraba "bicho.m3u8" sin la carpeta.
  static bool same_path(const std::string& a, const std::string& b) {
    auto name = [](const std::string& p) {
      size_t s = p.find_last_of("\\/");
      return widen(s == std::string::npos ? p : p.substr(s + 1));
    };
    return !a.empty() && lstrcmpiW(name(a).c_str(), name(b).c_str()) == 0;
  }

  // Con timeout: si Winamp está colgado, el bicho no se cuelga con él.
  static LRESULT ipc(HWND h, WPARAM wp, WPARAM id) {
    DWORD_PTR r = 0;
    if (!SendMessageTimeoutW(h, WM_USER, wp, (LPARAM)id, SMTO_ABORTIFHUNG, 300, &r)) return -1;
    return (LRESULT)r;
  }

  // IPC_GETPLAYLISTFILEW devuelve un puntero en la memoria de Winamp: se lee con ReadProcessMemory.
  std::string file_at(HWND h, LRESULT idx) const {
    if (idx < 0) return "";
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    HANDLE p = OpenProcess(PROCESS_VM_READ, FALSE, pid);
    if (!p) return "";
    std::string out;
    LRESULT ptr = ipc(h, (WPARAM)idx, IPC_GETPLAYLISTFILEW);
    if (ptr > 0) {
      wchar_t buf[1024];
      SIZE_T got = 0;
      // Puede cruzar el final de una página: se lee de a pedazos hasta encontrar el 0.
      size_t n = 0;
      while (n < 1023) {
        size_t chunk = 64;
        if (n + chunk > 1023) chunk = 1023 - n;
        if (!ReadProcessMemory(p, (LPCVOID)(ptr + n * sizeof(wchar_t)), buf + n, chunk * sizeof(wchar_t), &got) || !got)
          break;
        size_t k = n, end = n + got / sizeof(wchar_t);
        while (k < end && buf[k]) ++k;
        n = end;
        if (k < end) {
          n = k;
          break;
        }
      }
      buf[n] = 0;
      out = narrow(buf, n);
    }
    if (out.empty()) {
      ptr = ipc(h, (WPARAM)idx, IPC_GETPLAYLISTFILE);
      char buf[1024];
      SIZE_T got = 0;
      if (ptr > 0 && ReadProcessMemory(p, (LPCVOID)ptr, buf, 260, &got) && got) {
        buf[got < sizeof buf ? got : sizeof buf - 1] = 0;
        // Las rutas ANSI vienen en la página de códigos del sistema.
        wchar_t w[1024];
        int n = MultiByteToWideChar(CP_ACP, 0, buf, -1, w, 1024);
        if (n > 1) out = narrow(w, (size_t)n - 1);
      }
    }
    CloseHandle(p);
    return out;
  }

  // "123. Artista - Tema - Winamp" → "Artista - Tema" (por si no se pudo leer el archivo).
  static std::string title_from_window(HWND h) {
    wchar_t w[512];
    int n = GetWindowTextW(h, w, 512);
    std::string t = narrow(w, (size_t)(n > 0 ? n : 0));
    size_t dot = t.find(". ");
    if (dot != std::string::npos && dot < 6) t = t.substr(dot + 2);
    const char* suffix = " - Winamp";
    size_t s = t.rfind(suffix);
    if (s != std::string::npos) t = t.substr(0, s);
    // " [Paused]" / " [Stopped]"
    size_t br = t.rfind(" [");
    if (br != std::string::npos && t.back() == ']') t = t.substr(0, br);
    return trim(t);
  }

  std::string exe_;
};

}  // namespace

Player* make_winamp(const std::string& exe) { return new Winamp(exe); }
