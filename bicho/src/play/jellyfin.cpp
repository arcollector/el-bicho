#include "play/jellyfin.h"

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

JfItem read_item(const Json& o) {
  JfItem it;
  it.id = o["Id"].str();
  it.name = o["Name"].str();
  it.artist = o["AlbumArtist"].str();
  if (o["Artists"].size() > 0) it.artist = o["Artists"][0].str();
  it.album = o["Album"].str();
  it.path = o["Path"].str();
  it.ticks = (int64_t)o["RunTimeTicks"].num();
  return it;
}

}  // namespace

bool Jellyfin::call(const std::string& method, const std::string& path, const std::string& body, std::string* out,
                    std::string* err) {
  // Así se presenta un cliente de Jellyfin; con el token, además, quién es.
  std::string auth = "Authorization: MediaBrowser Client=\"bicho\", Device=\"bicho\", DeviceId=\"bicho-musical\", Version=\"1\"";
  if (!token_.empty()) auth += ", Token=\"" + token_ + "\"";
  std::vector<std::string> h = {auth};
  if (!body.empty()) h.push_back("Content-Type: application/json");
  HttpOptions o;
  o.max_body = 8 << 20;
  o.timeout_ms = 15000;
  HttpsResult r = http_request(method, url_ + path, h, body, o);
  if (!r.ok) {
    if (err) *err = r.error;
    return false;
  }
  if (r.status < 200 || r.status >= 300) {
    if (err) *err = "HTTP " + std::to_string(r.status) + (r.body.empty() ? "" : ": " + r.body.substr(0, 200));
    return false;
  }
  if (out) *out = r.body;
  return true;
}

bool Jellyfin::login(const std::string& url, const std::string& user, const std::string& pass, std::string* err) {
  url_ = url;
  while (!url_.empty() && url_.back() == '/') url_.pop_back();
  token_.clear();
  std::string body;
  if (call("GET", "/System/Info/Public", "", &body, err)) {
    Json j;
    if (Json::parse(body, j)) server_name = j["ServerName"].str() + " (Jellyfin " + j["Version"].str() + ")";
  }
  Json req = Json::object();
  req.set("Username", user);
  req.set("Pw", pass);
  if (!call("POST", "/Users/AuthenticateByName", req.dump(), &body, err)) return false;
  Json j;
  if (!Json::parse(body, j) || j["AccessToken"].str().empty()) {
    if (err) *err = "no token in the answer";
    return false;
  }
  token_ = j["AccessToken"].str();
  user_id_ = j["User"]["Id"].str();
  return true;
}

bool Jellyfin::counts(int* songs, int* albums, int* artists, std::string* err) {
  std::string body;
  if (!call("GET", "/Items/Counts?userId=" + user_id_, "", &body, err)) return false;
  Json j;
  if (!Json::parse(body, j)) return false;
  *songs = j["SongCount"].integer();
  *albums = j["AlbumCount"].integer();
  *artists = j["ArtistCount"].integer();
  return true;
}

bool Jellyfin::sessions(std::vector<JfSession>* out, std::string* err) {
  std::string body;
  if (!call("GET", "/Sessions", "", &body, err)) return false;
  Json j;
  if (!Json::parse(body, j)) return false;
  out->clear();
  for (size_t i = 0; i < j.size(); ++i) {
    const Json& s = j[i];
    JfSession x;
    x.id = s["Id"].str();
    x.client = s["Client"].str();
    x.device = s["DeviceName"].str();
    x.user = s["UserName"].str();
    x.remote = s["SupportsRemoteControl"].boolean();
    x.has_item = s["NowPlayingItem"].is_object();
    if (x.has_item) x.now = read_item(s["NowPlayingItem"]);
    const Json& ps = s["PlayState"];
    x.pos_ticks = (int64_t)ps["PositionTicks"].num();
    x.paused = ps["IsPaused"].boolean();
    x.volume = ps.has("VolumeLevel") ? ps["VolumeLevel"].integer() : -1;
    out->push_back(x);
  }
  return true;
}

bool Jellyfin::search(const std::string& text, int limit, std::vector<JfItem>* out, std::string* err) {
  std::string body;
  std::string q = "/Items?userId=" + user_id_ + "&Recursive=true&IncludeItemTypes=Audio&Fields=Path&Limit=" +
                  std::to_string(limit) + "&SearchTerm=" + qs(text);
  if (!call("GET", q, "", &body, err)) return false;
  Json j;
  if (!Json::parse(body, j)) return false;
  out->clear();
  const Json& items = j["Items"];
  for (size_t i = 0; i < items.size(); ++i) out->push_back(read_item(items[i]));
  return true;
}

bool Jellyfin::play(const std::string& session, const std::vector<std::string>& ids, const std::string& play_command,
                    std::string* err) {
  std::string list;
  for (const std::string& id : ids) list += (list.empty() ? "" : ",") + id;
  return call("POST", "/Sessions/" + session + "/Playing?playCommand=" + play_command + "&itemIds=" + list, "", nullptr,
              err);
}

bool Jellyfin::command(const std::string& session, const std::string& cmd, std::string* err) {
  return call("POST", "/Sessions/" + session + "/Playing/" + cmd, "", nullptr, err);
}

bool Jellyfin::set_volume(const std::string& session, int pct, std::string* err) {
  Json args = Json::object();
  args.set("Volume", std::to_string(pct));
  Json b = Json::object();
  b.set("Name", "SetVolume");
  b.set("Arguments", args);
  return call("POST", "/Sessions/" + session + "/Command", b.dump(), nullptr, err);
}

bool Jellyfin::use_key(const std::string& url, const std::string& key, std::string* err) {
  url_ = url;
  while (!url_.empty() && url_.back() == '/') url_.pop_back();
  token_.clear();
  std::string body;
  if (call("GET", "/System/Info/Public", "", &body, err)) {
    Json j;
    if (Json::parse(body, j)) server_name = j["ServerName"].str() + " (Jellyfin " + j["Version"].str() + ")";
  }
  token_ = key;
  if (!call("GET", "/Users", "", &body, err)) return false;
  Json j;
  if (!Json::parse(body, j) || j.size() == 0) {
    if (err) *err = "no users";
    return false;
  }
  user_id_ = j[0]["Id"].str();
  return true;
}
