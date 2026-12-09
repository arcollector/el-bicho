#include "os/fs.h"
#include "play/player.h"

bool write_playlist(const std::string& path, const std::vector<PlaylistItem>& items) {
  std::string s;
#ifdef _WIN32
  const char* nl = "\r\n";
#else
  const char* nl = "\n";
#endif
  s += "#EXTM3U";
  s += nl;
  for (const PlaylistItem& it : items) {
    s += "#EXTINF:" + std::to_string(it.duration_s > 0 ? it.duration_s : -1) + "," + it.title + nl;
    s += it.path + nl;
  }
  return write_file_atomic(path, s);
}
