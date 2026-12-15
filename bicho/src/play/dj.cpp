#include "play/dj.h"

#include <cstdio>
#include <set>

#include "core/i18n.h"
#include "core/strutil.h"

namespace {

const char* kDash = " \xE2\x80\x94 ";  // " — "

std::string esc(const std::string& s) { return md_escape(s); }

std::string artist_of(const Library& lib, int t) {
  const LibTrack& tr = lib.tracks[t];
  return tr.artist.empty() ? lib.albums[tr.album].artist : tr.artist;
}

}  // namespace

std::string md_escape(const std::string& s) {
  std::string o;
  for (char c : s) {
    if (c == '*' || c == '`' || c == '[' || c == ']' || c == '{' || c == '}' || c == '\\') o += '\\';
    o += c;
  }
  return o;
}

std::string track_artist(const Library& lib, int t) { return artist_of(lib, t); }

void dj_fill(const Library& lib, const std::vector<int>& tracks, DjAnswer& a) {
  a.lines.clear();
  a.play.clear();
  for (size_t i = 0; i < tracks.size(); ++i) {
    int t = tracks[i];
    if ((int)i < kMaxListLines) a.lines.push_back(track_line(lib, t, (int)i + 1));
    MsgTrack m;
    m.path = lib.track_key(t);  // sin la clave del servidor: esto se guarda en el chat
    m.title = artist_of(lib, t) + " - " + (lib.tracks[t].title.empty() ? lib.tracks[t].rel_path : lib.tracks[t].title);
    m.duration_s = lib.tracks[t].duration_s;
    a.play.push_back(m);
  }
  if ((int)tracks.size() > kMaxListLines)
    a.lines.push_back(t("dj.more", (int64_t)tracks.size() - kMaxListLines));
}

std::string format_time(int s) {
  if (s < 0) s = 0;
  char b[32];
  if (s >= 3600) std::snprintf(b, sizeof b, "%d:%02d:%02d", s / 3600, s / 60 % 60, s % 60);
  else std::snprintf(b, sizeof b, "%02d:%02d", s / 60, s % 60);
  return b;
}

std::string track_line(const Library& lib, int t, int n) {
  const LibTrack& tr = lib.tracks[t];
  char num[16];
  std::snprintf(num, sizeof num, "%02d", n);
  std::string title = tr.title.empty() ? tr.rel_path : tr.title;
  std::string line = std::string(num) + " " + title + kDash + artist_of(lib, t);
  if (tr.duration_s > 0) line += " " + format_time(tr.duration_s);
  return line;
}

DjAnswer dj_answer(const Library& lib, const SearchResult& r, const std::string& query, const std::string& player) {
  DjAnswer a;
  if (lib.empty()) {
    a.text = t("dj.no_library");
    return a;
  }
  if (r.kind == SearchResult::None || r.tracks.empty()) {
    a.text = t("dj.not_found", {{"query", esc(query)}, {"links", web_links(query)}});
    return a;
  }
  dj_fill(lib, r.tracks, a);

  (void)player;
  const std::string sounds;  // nada de "Ya suena en Winamp": la lista en pantalla ya lo dice
  switch (r.kind) {
    case SearchResult::Track: {
      const LibTrack& tk = lib.tracks[r.track];
      const LibAlbum& al = lib.albums[tk.album];
      a.text = t("dj.track", {{"track", esc(tk.title)}, {"artist", esc(artist_of(lib, r.track))}, {"album", esc(al.album)},
                              {"year", al.year ? " (" + std::to_string(al.year) + ")" : ""}}) +
               sounds;
      break;
    }
    case SearchResult::Album: {
      const LibAlbum& al = lib.albums[r.album];
      a.text = t("dj.album", (int64_t)al.tracks.size(),
                 {{"album", esc(al.album)}, {"artist", esc(al.artist)}, {"year", al.year ? " (" + std::to_string(al.year) + ")" : ""}}) +
               sounds;
      break;
    }
    case SearchResult::Artist: {
      std::set<int> albums;
      for (int ti : r.tracks) albums.insert(lib.tracks[ti].album);
      a.text = t("dj.artist", {{"artist", esc(r.artist)}, {"albums", t("dj.albums", (int64_t)albums.size())},
                               {"tracks", t("common.tracks", (int64_t)r.tracks.size())}}) +
               sounds;
      break;
    }
    default:
      break;
  }
  return a;
}

namespace {
// Todo lo que no es letra, número o -._~ va como %XX (en UTF-8, byte a byte).
std::string pct(const std::string& s, bool keep_unreserved) {
  static const char* hex = "0123456789ABCDEF";
  std::string u;
  for (unsigned char c : s) {
    bool plain = keep_unreserved ? ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                                    c == '-' || c == '.' || c == '_' || c == '~')
                                 : !(c <= ' ' || c == '%' || c == '(' || c == ')' || c == '[' || c == ']');
    if (plain) {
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

std::string web_search_url(const std::string& service, const std::string& query) {
  std::string q = pct(query, true);
  if (service == "ytmusic") return "https://music.youtube.com/search?q=" + q;
  if (service == "spotify") return "https://open.spotify.com/search/" + q;
  if (service == "youtube") return "https://www.youtube.com/results?search_query=" + q;
  return "";
}

std::string web_link(const std::string& service, const std::string& query) {
  return "bicho:web/" + service + "/" + pct(query, false);
}

std::string web_links(const std::string& query) {
  return "[YouTube Music](" + web_link("ytmusic", query) + ") \xC2\xB7 [Spotify](" + web_link("spotify", query) +
         ") \xC2\xB7 [YouTube](" + web_link("youtube", query) + ")";
}
