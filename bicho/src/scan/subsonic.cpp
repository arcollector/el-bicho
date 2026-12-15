#include "scan/subsonic.h"

#include <cctype>
#include <map>

#include "core/json.h"
#include "net/https.h"
#include "scan/db.h"
#include "scan/model.h"
#include "scan/remote.h"
#include "scan/scanner.h"

namespace {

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

bool Subsonic::call(const std::string& method, const std::string& params, std::string* body, std::string* err) {
  std::string u = url_ + "/rest/" + method + ".view?apiKey=" + qs(key_) + "&v=1.16.1&c=bicho&f=json" + params;
  HttpOptions o;
  o.max_body = 16 << 20;
  o.timeout_ms = 20000;
  HttpsResult r = http_request("GET", u, {}, "", o);
  if (!r.ok) {
    if (err) *err = r.error;
    return false;
  }
  if (r.status != 200) {
    if (err) *err = "HTTP " + std::to_string(r.status);
    return false;
  }
  Json j;
  if (!Json::parse(r.body, j)) {
    if (err) *err = "not JSON";
    return false;
  }
  const Json& s = j["subsonic-response"];
  if (s["status"].str() != "ok") {
    if (err) *err = s["error"]["message"].str("error") + " (" + std::to_string(s["error"]["code"].integer()) + ")";
    return false;
  }
  *body = r.body;
  return true;
}

bool Subsonic::connect(const std::string& url, const std::string& api_key, std::string* err) {
  url_ = url;
  while (!url_.empty() && url_.back() == '/') url_.pop_back();
  key_ = api_key;
  std::string body;
  if (!call("ping", "", &body, err)) return false;
  Json j;
  Json::parse(body, j);
  const Json& s = j["subsonic-response"];
  server = s["type"].str("subsonic") + " " + s["serverVersion"].str(s["version"].str());
  open_subsonic = s["openSubsonic"].boolean();
  return true;
}

bool Subsonic::stats(int* songs, int* artists, bool* scanning, std::string* err) {
  std::string body;
  Json j;
  if (!call("getScanStatus", "", &body, err) || !Json::parse(body, j)) return false;
  const Json& st = j["subsonic-response"]["scanStatus"];
  *songs = st["count"].integer();
  *scanning = st["scanning"].boolean();
  if (!call("getArtists", "", &body, err) || !Json::parse(body, j)) return false;
  const Json& idx = j["subsonic-response"]["artists"]["index"];
  *artists = 0;
  for (size_t i = 0; i < idx.size(); ++i) *artists += (int)idx[i]["artist"].size();
  return true;
}

bool Subsonic::search(const std::string& text, int limit, std::vector<SubSong>* out, std::string* err) {
  std::string body;
  Json j;
  if (!call("search3", "&query=" + qs(text) + "&songCount=" + std::to_string(limit) + "&artistCount=0&albumCount=0",
            &body, err) ||
      !Json::parse(body, j))
    return false;
  const Json& songs = j["subsonic-response"]["searchResult3"]["song"];
  out->clear();
  for (size_t i = 0; i < songs.size(); ++i) {
    const Json& s = songs[i];
    SubSong x;
    x.id = s["id"].str();
    x.title = s["title"].str();
    x.artist = s["artist"].str();
    x.album = s["album"].str();
    x.suffix = s["suffix"].str();
    x.path = s["path"].str();
    x.year = s["year"].integer();
    x.duration_s = s["duration"].integer();
    x.track = s["track"].integer();
    out->push_back(x);
  }
  return true;
}

std::string Subsonic::stream_url(const std::string& id, int mp3_kbps) const {
  std::string u = url_ + "/rest/stream.view?apiKey=" + qs(key_) + "&v=1.16.1&c=bicho&id=" + qs(id);
  if (mp3_kbps > 0) u += "&format=mp3&maxBitRate=" + std::to_string(mp3_kbps);
  return u;
}

bool Subsonic::sync(Db& db, bool if_changed, const std::atomic<bool>& cancel,
                    const std::function<void(int, int, const std::string&)>& on_album, SyncResult* out,
                    std::string* err) {
  *out = SyncResult();
  std::string root = remote_root(url_);
  std::string body;
  Json j;
  if (!call("getScanStatus", "", &body, err) || !Json::parse(body, j)) return false;
  std::string last = j["subsonic-response"]["scanStatus"]["lastScan"].str();
  std::string meta_key = "subsonic_scan:" + url_;
  if (if_changed && !last.empty() && db.meta(meta_key) == last) {
    out->skipped = true;
    return true;
  }

  // Los discos, de a 500.
  std::vector<AlbumInfo> albums;
  std::map<std::string, size_t> by_id;
  const int kPage = 500;
  for (int off = 0;; off += kPage) {
    if (cancel) return false;
    if (!call("getAlbumList2", "&type=alphabeticalByName&size=" + std::to_string(kPage) + "&offset=" + std::to_string(off),
              &body, err) ||
        !Json::parse(body, j))
      return false;
    const Json& list = j["subsonic-response"]["albumList2"]["album"];
    for (size_t i = 0; i < list.size(); ++i) {
      const Json& x = list[i];
      AlbumInfo a;
      a.root = root;
      a.rel_path = x["id"].str();
      if (a.rel_path.empty() || by_id.count(a.rel_path)) continue;
      a.artist = x["artist"].str();
      a.album = x["name"].str();
      a.year = x["year"].integer();
      a.genre = x["genre"].str();
      a.label = x["recordLabels"][(size_t)0]["name"].str();
      by_id[a.rel_path] = albums.size();
      albums.push_back(a);
    }
    if ((int)list.size() < kPage) break;
  }

  // Los temas, de a 500: search3 con el texto vacío los devuelve todos.
  std::vector<std::map<std::string, int>> suffixes(albums.size());
  for (int off = 0;; off += kPage) {
    if (cancel) return false;
    if (!call("search3", "&query=&artistCount=0&albumCount=0&songCount=" + std::to_string(kPage) +
                             "&songOffset=" + std::to_string(off),
              &body, err) ||
        !Json::parse(body, j))
      return false;
    const Json& songs = j["subsonic-response"]["searchResult3"]["song"];
    for (size_t i = 0; i < songs.size(); ++i) {
      const Json& s = songs[i];
      auto it = by_id.find(s["albumId"].str());
      if (it == by_id.end()) continue;
      TrackInfo t;
      t.rel_path = s["id"].str();
      if (t.rel_path.empty()) continue;
      t.disc = s["discNumber"].integer();
      t.tracknum = s["track"].integer();
      t.title = s["title"].str();
      t.artist = s["artist"].str();
      t.genre = s["genre"].str();
      t.duration_s = s["duration"].integer();
      std::string suf = s["suffix"].str();
      for (char& c : suf) c = (char)tolower((unsigned char)c);
      ++suffixes[it->second][suf];
      albums[it->second].tracks.push_back(t);
    }
    if ((int)songs.size() < kPage) break;
  }

  // Formato: "mp3" solo si son todos MP3 (si no, el tema va pasado a MP3); si no, el que más hay.
  for (size_t i = 0; i < albums.size(); ++i) {
    const std::map<std::string, int>& m = suffixes[i];
    int best = 0;
    for (const auto& kv : m)
      if (kv.first != "mp3" && kv.second > best) {
        best = kv.second;
        albums[i].format = kv.first;
      }
    if (albums[i].format.empty() && !m.empty()) albums[i].format = "mp3";
  }

  db.begin();
  std::vector<std::string> seen;
  int total = 0;
  for (const AlbumInfo& a : albums) total += !a.tracks.empty();
  for (const AlbumInfo& a : albums) {
    if (cancel) break;
    if (a.tracks.empty()) continue;
    if (!db.save_album(a)) {
      db.commit();
      if (err) *err = db.error();
      return false;
    }
    seen.push_back(a.rel_path);
    ++out->albums;
    out->tracks += (int)a.tracks.size();
    if (on_album) on_album(out->albums, total, album_line(a));
  }
  if (cancel) {
    db.commit();
    return false;
  }
  out->removed = db.remove_missing(root, "", seen);
  db.commit();
  db.remove_orphan_artists();
  if (!last.empty()) db.set_meta(meta_key, last);
  return true;
}
