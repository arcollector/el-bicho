#include "scan/tags.h"

#include <fileref.h>
#include <tfile.h>
#include <tag.h>
#include <tpropertymap.h>

#include "core/strutil.h"
#ifdef _WIN32
#include "os/win32/utf16.h"
#endif

namespace {

std::string s8(const TagLib::String& s) { return trim(s.to8Bit(true)); }

int leading_int(const std::string& s) {
  int n = 0, digits = 0;
  for (char c : s) {
    if (c < '0' || c > '9') break;
    if (++digits > 4) break;
    n = n * 10 + (c - '0');
  }
  return n;
}

std::string first(const TagLib::PropertyMap& p, const char* key) {
  auto it = p.find(key);
  if (it == p.end() || it->second.isEmpty()) return "";
  return s8(it->second.front());
}

// El bloque Lyrics3v2 del final del archivo (sin el tamaño ni "LYRICS200"), o vacío si no hay.
std::string lyrics3_block(TagLib::File* f) {
  if (!f || !f->isOpen()) return "";
  long len = (long)f->length();
  if (len < 128 + 15 + 11) return "";
  f->seek(len - 128 - 15);
  TagLib::ByteVector end = f->readBlock(15 + 3);
  if (end.size() != 18 || end.mid(6, 9) != "LYRICS200" || end.mid(15, 3) != "TAG") return "";
  long size = 0;
  for (int i = 0; i < 6; ++i) {
    char c = end[i];
    if (c < '0' || c > '9') return "";
    size = size * 10 + (c - '0');
  }
  if (size < 11 || size > (1 << 20) || size > len - 128 - 15) return "";
  f->seek(len - 128 - 15 - size);
  TagLib::ByteVector b = f->readBlock((size_t)size);
  if ((long)b.size() != size || !b.startsWith("LYRICSBEGIN")) return "";
  return std::string(b.data(), b.size());
}

}  // namespace

void apply_lyrics3(const std::string& block, FileTags& t) {
  if (block.compare(0, 11, "LYRICSBEGIN") != 0) return;
  size_t p = 11;
  while (p + 8 <= block.size()) {
    std::string id = block.substr(p, 3);
    size_t n = 0;
    for (size_t i = p + 3; i < p + 8; ++i) {
      if (block[i] < '0' || block[i] > '9') return;
      n = n * 10 + (size_t)(block[i] - '0');
    }
    p += 8;
    if (p + n > block.size()) return;
    // Latin-1 → UTF-8.
    std::string v;
    for (size_t i = p; i < p + n; ++i) {
      unsigned char c = (unsigned char)block[i];
      if (c < 0x80) v += (char)c;
      else {
        v += (char)(0xC0 | (c >> 6));
        v += (char)(0x80 | (c & 0x3F));
      }
    }
    v = trim(v);
    p += n;
    std::string* dst = id == "ETT" ? &t.title : id == "EAR" ? &t.artist : id == "EAL" ? &t.album : nullptr;
    if (!dst || v.empty()) continue;
    if (dst->empty() || lower_ascii(v).compare(0, dst->size(), lower_ascii(*dst)) == 0) *dst = v;
  }
}

std::string audio_format(const std::string& name) {
  size_t dot = name.rfind('.');
  if (dot == std::string::npos) return "";
  std::string ext = lower_ascii(name.substr(dot + 1));
  static const char* kAudio[] = {"mp3", "flac", "ogg", "oga", "opus", "m4a", "wma", "ape", "wv", "mpc", "aac", "wav", "aiff", "aif"};
  for (const char* a : kAudio)
    if (ext == a) return ext;
  return "";
}

bool is_audio_file(const std::string& name) { return !audio_format(name).empty(); }

FileTags read_tags(const std::string& path) {
  FileTags t;
  try {
#ifdef _WIN32
    std::wstring w = widen(path);
    TagLib::FileRef f(w.c_str(), true, TagLib::AudioProperties::Fast);
#else
    TagLib::FileRef f(path.c_str(), true, TagLib::AudioProperties::Fast);
#endif
    if (f.isNull()) return t;
    // TagLib "abre" cualquier cosa con extensión .mp3: si no encontró audio adentro, está roto.
    TagLib::AudioProperties* ap = f.audioProperties();
    if (!ap || ap->sampleRate() <= 0) return t;
    t.ok = true;
    t.duration_s = ap->lengthInSeconds();
    if (TagLib::Tag* tag = f.tag()) {
      t.title = s8(tag->title());
      t.artist = s8(tag->artist());
      t.album = s8(tag->album());
      t.genre = s8(tag->genre());
      t.year = (int)tag->year();
      t.track = (int)tag->track();
      TagLib::PropertyMap p = tag->properties();
      t.album_artist = first(p, "ALBUMARTIST");
      t.label = first(p, "LABEL");
      if (t.label.empty()) t.label = first(p, "ORGANIZATION");
      t.disc = leading_int(first(p, "DISCNUMBER"));
      if (t.year < 1900 || t.year > 2099) t.year = 0;
    }
    apply_lyrics3(lyrics3_block(f.file()), t);
  } catch (...) {
    t = FileTags();
  }
  return t;
}
