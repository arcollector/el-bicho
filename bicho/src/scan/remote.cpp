#include "scan/remote.h"

#include <map>
#include "os/thread.h"

namespace {

const char kPrefix[] = "subsonic:";

Mutex g_mu;
std::map<std::string, std::string>& keys() {
  static std::map<std::string, std::string> k;
  return k;
}

std::string qs(const std::string& s) {
  static const char* hex = "0123456789ABCDEF";
  std::string u;
  for (unsigned char c : s) {
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_' ||
        c == '~') {
      u += (char)c;
    } else {
      u += '%';
      u += hex[c >> 4];
      u += hex[c & 15];
    }
  }
  return u;
}

}  // namespace

bool is_remote_root(const std::string& root) { return root.compare(0, sizeof(kPrefix) - 1, kPrefix) == 0; }

std::string remote_root(const std::string& url) { return kPrefix + url; }

std::string remote_url(const std::string& root) {
  return is_remote_root(root) ? root.substr(sizeof(kPrefix) - 1) : std::string();
}

void remote_set_key(const std::string& url, const std::string& key) {
  Lock l(g_mu);
  keys()[url] = key;
}

std::string remote_key(const std::string& url) {
  Lock l(g_mu);
  auto it = keys().find(url);
  return it == keys().end() ? std::string() : it->second;
}

std::string remote_stream_url(const std::string& root, const std::string& id, bool to_mp3) {
  std::string url = remote_url(root), key = remote_key(url);
  if (key.empty()) return "";
  std::string u = url + "/rest/stream.view?apiKey=" + qs(key) + "&v=1.16.1&c=bicho&id=" + qs(id);
  if (to_mp3) u += "&format=mp3&maxBitRate=320";
  return u;
}

std::string remote_cover_url(const std::string& root, const std::string& album_id, int size) {
  std::string url = remote_url(root), key = remote_key(url);
  if (key.empty()) return "";
  return url + "/rest/getCoverArt.view?apiKey=" + qs(key) + "&v=1.16.1&c=bicho&id=" + qs("al-" + album_id) +
         "&size=" + std::to_string(size);
}

std::string remote_key_of_url(const std::string& link) {
  size_t rest = link.find("/rest/stream.view?");
  if (rest == std::string::npos || link.compare(0, 4, "http") != 0) return "";
  size_t q = link.find('?', rest);
  std::string id;
  for (size_t p = q + 1; p < link.size();) {
    size_t amp = link.find('&', p);
    if (amp == std::string::npos) amp = link.size();
    if (link.compare(p, 3, "id=") == 0) {
      for (size_t i = p + 3; i < amp; ++i) {  // los ids son letras y números; por las dudas, %XX
        if (link[i] == '%' && i + 2 < amp) {
          id += (char)std::stoi(link.substr(i + 1, 2), nullptr, 16);
          i += 2;
        } else {
          id += link[i];
        }
      }
    }
    p = amp + 1;
  }
  if (id.empty()) return "";
  return remote_root(link.substr(0, rest)) + "#" + id;
}
