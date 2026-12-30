// Winamp 2.x/5.x through its message API (IPC). Everything exists since Winamp 2.9 / 5.0, on 98 and XP.
// The messages are A ones (numbers, or bytes in WM_COPYDATA); paths go as UTF-16 on NT and ANSI on 9x.
#include <windows.h>

#include <cstring>

#include "core/i18n.h"
#include "core/strutil.h"
#include "os/fs.h"
#include "os/process.h"
#include "os/thread.h"
#include "os/win32/utf16.h"
#include "play/player.h"
#include "scan/library.h"

namespace {

// From wa_ipc.h (Winamp SDK).
constexpr WPARAM IPC_GETVERSION = 0;            // 0x5010 = 5.1, 0x2091 = 2.91
constexpr WPARAM IPC_PLAYFILE = 100;            // WM_COPYDATA: adds a file or playlist (char*)
constexpr WPARAM IPC_PLAYFILEW = 1100;          // same, wchar_t*
constexpr WPARAM IPC_DELETE = 101;              // clears the playlist
constexpr WPARAM IPC_STARTPLAY = 102;
constexpr WPARAM IPC_SETPLAYLISTPOS = 121;      // wparam: index
constexpr WPARAM IPC_SETVOLUME = 122;           // wparam: 0..255; -666 asks for it
constexpr WPARAM IPC_ISPLAYING = 104;           // 1 playing, 3 paused, 0 stopped
constexpr WPARAM IPC_GETOUTPUTTIME = 105;       // wparam 0: position in ms; 1: length in seconds
constexpr WPARAM IPC_JUMPTOTIME = 106;          // wparam: ms; 0 ok, -1 not playing, 1 past the end
constexpr WPARAM IPC_GETLISTPOS = 125;
constexpr WPARAM IPC_GETINFO = 126;             // wparam 1: kbps of the playing track
constexpr WPARAM IPC_GETLISTLENGTH = 124;
constexpr WPARAM IPC_GETWND = 260;             // wparam IPC_GETWND_PE (1): the playlist window
constexpr WPARAM IPC_PE_DELETEINDEX = 104;      // to the playlist window: deletes that row
constexpr WPARAM IPC_GETPLAYLISTFILE = 211;     // char* inside Winamp's process
constexpr WPARAM IPC_GETPLAYLISTFILEW = 214;    // wchar_t* (Winamp 5.13+)
constexpr WPARAM WINAMP_PLAY = 40045, WINAMP_PAUSE = 40046, WINAMP_STOP = 40047, WINAMP_NEXT = 40048,
                 WINAMP_PREV = 40044;

class Winamp : public Player {
 public:
  explicit Winamp(const std::string& exe) : exe_(exe) {}
  const char* name() const override { return "Winamp"; }

  bool open(const std::string& playlist, bool enqueue, std::string* err) override {
    // Running: the playlist goes by messages. Starting another winamp.exe to hand it to the first one
    // steals the focus from BiCHO and hangs if Winamp has a dialog open.
    // If it does not answer, another winamp.exe would not reach it either: hung processes pile up.
    if (HWND h = window()) {
      {
        Lock l(mu_);
        pending_.clear();
      }
      if (send_playlist(h, playlist, enqueue)) return true;
      if (err) *err = t("player.winamp_stuck");
      return false;
    }
    // Closed: Winamp starts empty-handed and the list goes by messages once its window answers (status(),
    // from the monitor). Given on the command line, some Winamps (the one on 98) take the .m3u8 for a
    // track: "bicho", 0:00.
    std::string e;
    if (!spawn_process(exe_, {}, &e)) {
      if (err) *err = t("player.not_found", {{"path", exe_}, {"error", e}});
      return false;
    }
    Lock l(mu_);
    pending_ = playlist;
    pending_enqueue_ = enqueue;
    pending_until_ = GetTickCount() + kStartMs;
    seen_at_ = 0;
    return true;
  }

  bool command(PlayerCmd c) override {
    HWND h = window();
    if (!h) return false;
    WPARAM id = 0;
    // Winamp's pause button toggles, and its play, while paused, restarts the track (a two-hour mix goes back
    // to the start). Resuming is pause again; pausing something already paused does nothing.
    LRESULT st = ipc(h, 0, IPC_ISPLAYING);
    switch (c) {
      case PlayerCmd::Play: id = st == 3 ? WINAMP_PAUSE : st == 1 ? 0 : WINAMP_PLAY; break;
      case PlayerCmd::Pause: id = st == 1 ? WINAMP_PAUSE : 0; break;
      case PlayerCmd::Stop: id = WINAMP_STOP; break;
      case PlayerCmd::Next: id = WINAMP_NEXT; break;
      case PlayerCmd::Prev: id = WINAMP_PREV; break;
    }
    if (!id) return true;  // already as asked
    return PostMessageA(h, WM_COMMAND, id, 0) != 0;
  }

  NowPlaying status() override {
    NowPlaying np;
    HWND h = window();
    deliver(h);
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

  bool starting() override {
    Lock l(mu_);
    return !pending_.empty();
  }

  bool jump(int index) override {
    {
      Lock l(mu_);
      if (!pending_.empty()) return false;  // its own old list is still there
    }
    HWND h = window();
    if (!h || index < 0 || ipc(h, 0, IPC_GETLISTLENGTH) <= index) return false;
    ipc(h, (WPARAM)index, IPC_SETPLAYLISTPOS);
    // The play button, not IPC_STARTPLAY: that one goes back to the first in the list.
    DWORD_PTR r = 0;
    return SendMessageTimeoutA(h, WM_COMMAND, WINAMP_PLAY, 0, SMTO_ABORTIFHUNG, 300, &r) != 0;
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
    SendMessageTimeoutA(pe, WM_USER, IPC_PE_DELETEINDEX, (LPARAM)at, SMTO_ABORTIFHUNG, 300, &r);
    if (ipc(h, 0, IPC_GETLISTLENGTH) != n - 1) return false;
    if (at == cur && state != 0) {
      // Winamp keeps playing the one that is gone: move to the one now in its place (or stop, if it was last).
      if (state == 1 && at < n - 1) {
        jump((int)at);
      } else {
        command(PlayerCmd::Stop);
        if (at < n - 1) ipc(h, (WPARAM)at, IPC_SETPLAYLISTPOS);
      }
    }
    return true;
  }

  // Reading each row's name from Winamp one by one, now and then one came back wrong: tracks were left over.
  // This way only the playing one is read.
  bool relist(const std::string& playlist, const std::vector<std::string>& files, const std::vector<bool>& out) override {
    HWND h = window();
    const LRESULT n = (LRESULT)files.size();
    if (!h || files.size() != out.size() || ipc(h, 0, IPC_GETLISTLENGTH) != n) return false;
    const LRESULT cur = ipc(h, 0, IPC_GETLISTPOS), state = ipc(h, 0, IPC_ISPLAYING);
    if (cur < 0 || cur >= n || state < 0) return false;
    bool same = false;
    for (int i = 0; i < 5 && !same; ++i) same = path_key(file_at(h, cur)) == path_key(files[(size_t)cur]);
    if (!same) return false;
    LRESULT at = 0, count = 0;  // the new position of the playing one, or of the next one left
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
  HWND window() const { return FindWindowA("Winamp v1.x", nullptr); }

  // The list for the Winamp that was just started: a while after its window shows up (it is still loading
  // its own list then) and answers, by messages.
  void deliver(HWND h) {
    std::string playlist;
    bool enqueue = false;
    {
      Lock l(mu_);
      if (pending_.empty()) return;
      DWORD now = GetTickCount();
      if ((LONG)(now - pending_until_) > 0) {  // it never came up
        pending_.clear();
        return;
      }
      if (!h) return;
      if (!seen_at_) seen_at_ = now ? now : 1;
      if (now - seen_at_ < kSettleMs || ipc(h, 0, IPC_GETVERSION) < 0) return;
      playlist = pending_;
      enqueue = pending_enqueue_;
    }
    if (!send_playlist(h, playlist, enqueue)) return;  // tried again on the next status
    Lock l(mu_);
    if (pending_ == playlist) pending_.clear();
  }

  // Replace: clear, add the .m3u8 (Winamp expands it) and start from the first.
  bool send_playlist(HWND h, const std::string& playlist, bool enqueue) {
    LRESULT ver = ipc(h, 0, IPC_GETVERSION);
    if (ver < 0) return false;
    if (!enqueue && ipc(h, 0, IPC_DELETE) < 0) return false;
    LRESULT before = enqueue ? ipc(h, 0, IPC_GETLISTLENGTH) : 0;
    COPYDATASTRUCT cd = {};
    std::wstring w = widen(playlist);
    std::string a;
    if (ver >= 0x5010 && win_is_nt()) {  // IPC_PLAYFILEW since Winamp 5.1 (on 9x, the ANSI path)
      cd.dwData = IPC_PLAYFILEW;
      cd.lpData = (void*)w.c_str();
      cd.cbData = (DWORD)((w.size() + 1) * sizeof(wchar_t));
    } else {
      a = to_ansi(playlist);
      cd.dwData = IPC_PLAYFILE;
      cd.lpData = (void*)a.c_str();
      cd.cbData = (DWORD)a.size() + 1;
    }
    DWORD_PTR r = 0;
    if (!SendMessageTimeoutA(h, WM_COPYDATA, 0, (LPARAM)&cd, SMTO_ABORTIFHUNG, 3000, &r)) return false;
    // Sometimes Winamp does not open the playlist: it adds it as if it were a track ("1. bicho") and hangs trying
    // to play it. If so, that row is removed and the tracks go one by one.
    if (before >= 0 && ipc(h, 0, IPC_GETLISTLENGTH) == before + 1 && same_path(file_at(h, before), playlist)) {
      HWND pe = (HWND)ipc(h, 1, IPC_GETWND);
      DWORD_PTR ignored = 0;
      if (pe) SendMessageTimeoutA(pe, WM_USER, IPC_PE_DELETEINDEX, (LPARAM)before, SMTO_ABORTIFHUNG, 300, &ignored);
      if (!pe || ipc(h, 0, IPC_GETLISTLENGTH) != before) return false;
      if (!add_each(h, playlist)) return false;
    }
    if (!enqueue) {
      ipc(h, 0, IPC_SETPLAYLISTPOS);
      ipc(h, 0, IPC_STARTPLAY);
    }
    return true;
  }

  // Each path in the .m3u8 (BiCHO wrote it: one line per track, the "#" lines are the details).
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
      std::string a = to_ansi(line);
      COPYDATASTRUCT cd = {};
      if (win_is_nt()) {
        cd.dwData = IPC_PLAYFILEW;
        cd.lpData = (void*)w.c_str();
        cd.cbData = (DWORD)((w.size() + 1) * sizeof(wchar_t));
      } else {
        cd.dwData = IPC_PLAYFILE;
        cd.lpData = (void*)a.c_str();
        cd.cbData = (DWORD)a.size() + 1;
      }
      DWORD_PTR r = 0;
      if (!SendMessageTimeoutA(h, WM_COPYDATA, 0, (LPARAM)&cd, SMTO_ABORTIFHUNG, 3000, &r)) return false;
    }
    return true;
  }

  // By name: when it happened, Winamp showed "bicho.m3u8" without the folder.
  static bool same_path(const std::string& a, const std::string& b) {
    auto name = [](const std::string& p) {
      size_t s = p.find_last_of("\\/");
      return s == std::string::npos ? p : p.substr(s + 1);
    };
    return !a.empty() && path_equal(name(a), name(b));
  }

  // With a timeout: if Winamp hangs, BiCHO does not hang with it.
  static LRESULT ipc(HWND h, WPARAM wp, WPARAM id) {
    DWORD_PTR r = 0;
    if (!SendMessageTimeoutA(h, WM_USER, wp, (LPARAM)id, SMTO_ABORTIFHUNG, 300, &r)) return -1;
    return (LRESULT)r;
  }

  // IPC_GETPLAYLISTFILE(W) returns a pointer into Winamp's memory: read with ReadProcessMemory.
  std::string file_at(HWND h, LRESULT idx) const {
    if (idx < 0) return "";
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    HANDLE p = OpenProcess(PROCESS_VM_READ, FALSE, pid);
    if (!p) return "";
    std::string out;
    LRESULT ptr = win_is_nt() ? ipc(h, (WPARAM)idx, IPC_GETPLAYLISTFILEW) : 0;  // 9x: the ANSI one
    if (ptr > 0) {
      wchar_t buf[1024];
      SIZE_T got = 0;
      // It may cross the end of a page: read in chunks until the 0.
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
        // ANSI paths come in the system code page.
        out = from_ansi(buf, strlen(buf));
      }
    }
    CloseHandle(p);
    return out;
  }

  // "123. Artist - Track - Winamp" -> "Artist - Track" (in case the file could not be read).
  static std::string title_from_window(HWND h) {
    typedef int(WINAPI * TextW)(HWND, LPWSTR, int);
    static const TextW text_w = win_is_nt() ? win_proc<TextW>("user32.dll", "GetWindowTextW") : nullptr;
    std::string t;
    if (text_w) {
      wchar_t w[512];
      int n = text_w(h, w, 512);
      t = narrow(w, (size_t)(n > 0 ? n : 0));
    } else {
      char a[512];
      int n = GetWindowTextA(h, a, 512);
      t = from_ansi(a, (size_t)(n > 0 ? n : 0));
    }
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
  static constexpr DWORD kStartMs = 30000;  // how long a starting Winamp gets to show its window
  static constexpr DWORD kSettleMs = 1500;  // from its window to sending it the list
  Mutex mu_;                                // pending_: open() on the window's thread, status() on the monitor's
  std::string pending_;                     // the list for the Winamp that is starting ("" = none)
  bool pending_enqueue_ = false;
  DWORD pending_until_ = 0, seen_at_ = 0;
};

}  // namespace

Player* make_winamp(const std::string& exe) { return new Winamp(exe); }
