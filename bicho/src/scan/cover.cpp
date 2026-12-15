#include "scan/cover.h"

#include <fileref.h>
#include <tvariant.h>

#include <algorithm>

#include "core/strutil.h"
#include "net/https.h"
#include "scan/library.h"
#include "scan/remote.h"
#include "os/fs.h"
#include "gui/image.h"
#ifdef _WIN32
#include "os/win32/utf16.h"
#endif

namespace {

Image square(const Image& img, int size) {
  if (img.empty()) return img;
  // Recorte centrado al cuadrado y después achicar.
  int s = std::min(img.w, img.h);
  Image c;
  c.w = c.h = s;
  c.rgba.resize((size_t)s * s * 4);
  int ox = (img.w - s) / 2, oy = (img.h - s) / 2;
  for (int y = 0; y < s; ++y)
    std::copy(img.rgba.begin() + ((size_t)(y + oy) * img.w + ox) * 4,
              img.rgba.begin() + ((size_t)(y + oy) * img.w + ox + s) * 4, c.rgba.begin() + (size_t)y * s * 4);
  return image_scale(c, size, size);
}

Image from_file(const std::string& path, int size) {
  std::string data;
  if (!read_file(path, data, 16 << 20)) return Image();
  return square(image_decode((const unsigned char*)data.data(), data.size()), size);
}

Image from_tags(const std::string& track, int size) {
  try {
#ifdef _WIN32
    std::wstring w = widen(track);
    TagLib::FileRef f(w.c_str(), false);
#else
    TagLib::FileRef f(track.c_str(), false);
#endif
    if (f.isNull()) return Image();
    for (const TagLib::VariantMap& m : f.complexProperties("PICTURE")) {
      auto it = m.find("data");
      if (it == m.end()) continue;
      TagLib::ByteVector b = it->second.toByteVector();
      Image img = square(image_decode((const unsigned char*)b.data(), b.size()), size);
      if (!img.empty()) return img;
    }
  } catch (...) {
  }
  return Image();
}

}  // namespace

Image find_cover(const std::string& album_dir, const std::string& first_track, int size) {
  std::vector<DirEntry> es;
  if (list_dir(album_dir, es)) {
    // Por orden de preferencia: folder, cover, front; después cualquier imagen con "front" o "cover".
    const char* names[] = {"folder", "cover", "front"};
    for (const char* n : names)
      for (const DirEntry& e : es) {
        if (e.is_dir) continue;
        std::string l = lower_ascii(e.name);
        if (l == std::string(n) + ".jpg" || l == std::string(n) + ".jpeg" || l == std::string(n) + ".png") {
          Image img = from_file(join_path(album_dir, e.name), size);
          if (!img.empty()) return img;
        }
      }
    for (const DirEntry& e : es) {
      std::string l = lower_ascii(e.name);
      if (e.is_dir || !(ends_with_icase(l, ".jpg") || ends_with_icase(l, ".png"))) continue;
      if (l.find("front") != std::string::npos || l.find("cover") != std::string::npos) {
        Image img = from_file(join_path(album_dir, e.name), size);
        if (!img.empty()) return img;
      }
    }
  }
  if (!first_track.empty()) {
    Image img = from_tags(first_track, size);
    if (!img.empty()) return img;
  }
  // Releases de escena: "00-artista-disco-web-2023.jpg" (o "000_..."), una sola imagen en la carpeta.
  // Sirve cualquier imagen: primero las que empiezan con 0, al final las que dicen "back".
  std::vector<std::pair<int, std::string>> any;
  for (const DirEntry& e : es) {
    std::string l = lower_ascii(e.name);
    if (e.is_dir || !(ends_with_icase(l, ".jpg") || ends_with_icase(l, ".jpeg") || ends_with_icase(l, ".png")))
      continue;
    int rank = (l.find("back") != std::string::npos ? 2 : 0) + (l[0] == '0' ? 0 : 1);
    any.push_back({rank, e.name});
  }
  std::sort(any.begin(), any.end());
  for (const auto& a : any) {
    Image img = from_file(join_path(album_dir, a.second), size);
    if (!img.empty()) return img;
  }
  return Image();
}

Image album_cover(const Library& lib, int album, int size) {
  const LibAlbum& a = lib.albums[album];
  if (is_remote_root(a.root)) {
    std::string url = remote_cover_url(a.root, a.rel_path, size);
    if (url.empty()) return Image();
    HttpOptions o;
    o.max_body = 8 << 20;
    o.timeout_ms = 2000;  // se pide en el hilo de la ventana (una vez por disco): localhost contesta enseguida
    HttpsResult r = http_request("GET", url, {}, "", o);
    if (!r.ok || r.status != 200) return Image();
    return square(image_decode((const unsigned char*)r.body.data(), r.body.size()), size);
  }
  return find_cover(lib.album_dir(album), a.tracks.empty() ? std::string() : lib.track_path(a.tracks[0]), size);
}
