#include "play/subsonic.h"

#include "core/json.h"
#include "net/https.h"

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
