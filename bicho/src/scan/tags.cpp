#include "scan/tags.h"

#include <fileref.h>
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

}  // namespace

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
  } catch (...) {
    t = FileTags();
  }
  return t;
}
