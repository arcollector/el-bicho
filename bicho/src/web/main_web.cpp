// bicho-web: el server del bicho web (Linux, en el VPS, detrás de Caddy).
//   bicho-web build discogs_YYYYMMDD_masters.xml.gz web.db
//   bicho-web ask   [--db web.db] [--ini bicho.ini] [--model proveedor:modelo] "pedido"
//   bicho-web serve [--db web.db] [--ini bicho.ini] [--model ...] [--port 8080] [--host 127.0.0.1]
//                   [--public carpeta] [--log web-log.db] [--per-ip 20] [--max-tokens-day 5000000] [--busy 8]
// Las claves del LLM: las de bicho.ini (--ini) o las variables DEEPSEEK_KEY, OPENROUTER_KEY, OPENAI_KEY, NVIDIA_KEY.
#include <arpa/inet.h>
#include <netinet/in.h>
#include <signal.h>
#include <sqlite3.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/config.h"
#include "core/i18n.h"
#include "core/json.h"
#include "core/strutil.h"
#include "llm/client.h"
#include "os/fs.h"
#include "web/agent.h"
#include "web/webdb.h"

namespace {

struct Opts {
  std::string db = "web.db", ini, model = "deepseek:deepseek-flash", host = "127.0.0.1", pub = "public",
              log = "web-log.db";
  int port = 8080, per_ip = 20, busy = 8;
  long long max_tokens_day = 5000000;
  std::vector<std::string> rest;
};

Opts parse(int argc, char** argv, int from) {
  Opts o;
  for (int i = from; i < argc; ++i) {
    std::string a = argv[i];
    auto val = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
    if (a == "--db") o.db = val();
    else if (a == "--ini") o.ini = val();
    else if (a == "--model") o.model = val();
    else if (a == "--host") o.host = val();
    else if (a == "--port") o.port = std::atoi(val().c_str());
    else if (a == "--public") o.pub = val();
    else if (a == "--log") o.log = val();
    else if (a == "--per-ip") o.per_ip = std::atoi(val().c_str());
    else if (a == "--busy") o.busy = std::atoi(val().c_str());
    else if (a == "--max-tokens-day") o.max_tokens_day = std::atoll(val().c_str());
    else o.rest.push_back(a);
  }
  return o;
}

LlmConfig make_llm(const Opts& o) {
  Config cfg;
  if (!o.ini.empty()) cfg.load(o.ini);
  auto env = [](const char* n, std::string& dst) {
    if (const char* v = std::getenv(n); v && *v) dst = v;
  };
  env("DEEPSEEK_KEY", cfg.deepseek_key);
  env("OPENROUTER_KEY", cfg.openrouter_key);
  env("OPENAI_KEY", cfg.openai_key);
  env("NVIDIA_KEY", cfg.nvidia_key);
  LlmConfig c = llm_config(cfg, o.model);
  c.timeout_ms = 60000;
  return c;
}

Json answer_json(const WebAnswer& a) {
  Json j = Json::object();
  j.set("ok", a.ok);
  j.set("text", a.text);
  j.set("title", a.title);
  if (!a.tracks.empty()) j.set("url", youtube_list_url(a.tracks));
  Json ts = Json::array();
  for (const WebTrack& t : a.tracks) {
    Json x = Json::object();
    x.set("yt", t.yt);
    x.set("artist", t.artist);
    x.set("title", t.title);
    x.set("album", t.album);
    x.set("year", t.year);
    x.set("duration", t.duration);
    ts.push(x);
  }
  j.set("tracks", ts);
  if (!a.ok) j.set("error", a.error);
  return j;
}

int cmd_build(const Opts& o) {
  if (o.rest.size() != 2) {
    std::fprintf(stderr, "usage: bicho-web build discogs_YYYYMMDD_masters.xml.gz web.db\n");
    return 2;
  }
  std::string err;
  WebDbStats st;
  time_t t0 = std::time(nullptr);
  bool ok = webdb_build(o.rest[0], o.rest[1], nullptr,
                        [](int64_t b, int64_t total, const WebDbStats& s) {
                          std::fprintf(stderr, "\r%3d%%  %lld albums, %lld videos", total ? (int)(b * 100 / total) : 0,
                                       (long long)s.albums, (long long)s.videos);
                        },
                        &st, &err);
  std::fprintf(stderr, "\n");
  if (!ok) {
    std::fprintf(stderr, "error: %s\n", err.c_str());
    return 1;
  }
  std::printf("masters: %lld\nalbums: %lld\nartists: %lld\nvideos: %lld (official: %lld)\n%lld s\n",
              (long long)st.masters, (long long)st.albums, (long long)st.artists, (long long)st.videos,
              (long long)st.official, (long long)(std::time(nullptr) - t0));
  return 0;
}

int cmd_ask(const Opts& o) {
  if (o.rest.size() != 1) {
    std::fprintf(stderr, "usage: bicho-web ask [--db web.db] [--ini bicho.ini] [--model p:m] \"request\"\n");
    return 2;
  }
  LlmConfig llm = make_llm(o);
  if (llm.kind == LlmKind::None) {
    std::fprintf(stderr, "no LLM: give --ini or a key variable, and --model\n");
    return 2;
  }
  WebAnswer a = web_ask(llm, o.db, o.rest[0]);
  std::fprintf(stderr, "%s", a.trace.c_str());
  std::fprintf(stderr, "%d ms, %d rounds, %d tokens in, %d out\n", a.ms, a.rounds, a.tokens_in, a.tokens_out);
  if (!a.ok) std::fprintf(stderr, "error: %s\n", a.error.c_str());
  std::printf("%s\n\n%s\n", a.title.c_str(), a.text.c_str());
  for (size_t i = 0; i < a.tracks.size(); ++i) {
    const WebTrack& t = a.tracks[i];
    std::printf("%2zu. %s - %s  [%s, %d]  %s\n", i + 1, t.artist.c_str(), t.title.c_str(), t.album.c_str(), t.year,
                t.yt.c_str());
  }
  if (!a.tracks.empty()) std::printf("\n%s\n", youtube_list_url(a.tracks).c_str());
  return a.ok ? 0 : 1;
}

// --- El server ------------------------------------------------------------------------------------

struct Server {
  Opts o;
  LlmConfig llm;
  std::mutex mu;
  std::map<std::string, int> per_ip;  // pedidos de hoy por IP (se borra al cambiar el día; no se guarda)
  long long tokens_today = 0;
  int today = 0;
  std::atomic<int> running{0};
  sqlite3* log = nullptr;

  static int day() { return (int)(std::time(nullptr) / 86400); }

  void open_log() {
    if (sqlite3_open(o.log.c_str(), &log) != SQLITE_OK) {
      std::fprintf(stderr, "can't open the log %s\n", o.log.c_str());
      sqlite3_close(log);
      log = nullptr;
      return;
    }
    // Lo que se pidió y lo que salió, sin nada de quién lo pidió.
    sqlite3_exec(log,
                 "CREATE TABLE IF NOT EXISTS asks(at INTEGER, q TEXT, ok INTEGER, n INTEGER, title TEXT, text TEXT, "
                 "ms INTEGER, rounds INTEGER, tokens_in INTEGER, tokens_out INTEGER, error TEXT, trace TEXT)",
                 nullptr, nullptr, nullptr);
  }

  void write_log(const std::string& q, const WebAnswer& a) {
    std::lock_guard<std::mutex> l(mu);
    if (!log) return;
    sqlite3_stmt* st = nullptr;
    sqlite3_prepare_v2(log, "INSERT INTO asks VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12)", -1, &st, nullptr);
    if (!st) return;
    sqlite3_bind_int64(st, 1, (sqlite3_int64)std::time(nullptr));
    sqlite3_bind_text(st, 2, q.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(st, 3, a.ok ? 1 : 0);
    sqlite3_bind_int(st, 4, (int)a.tracks.size());
    sqlite3_bind_text(st, 5, a.title.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 6, a.text.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(st, 7, a.ms);
    sqlite3_bind_int(st, 8, a.rounds);
    sqlite3_bind_int(st, 9, a.tokens_in);
    sqlite3_bind_int(st, 10, a.tokens_out);
    sqlite3_bind_text(st, 11, a.error.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 12, a.trace.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_step(st);
    sqlite3_finalize(st);
  }

  static void send_all(int fd, const std::string& s) {
    size_t off = 0;
    while (off < s.size()) {
      ssize_t n = ::send(fd, s.data() + off, s.size() - off, MSG_NOSIGNAL);
      if (n <= 0) return;
      off += (size_t)n;
    }
  }

  static void reply(int fd, int code, const std::string& type, const std::string& body) {
    const char* msg = code == 200 ? "OK" : code == 400 ? "Bad Request" : code == 404 ? "Not Found" : code == 429
                      ? "Too Many Requests" : code == 503 ? "Service Unavailable" : "Error";
    send_all(fd, "HTTP/1.1 " + std::to_string(code) + " " + msg + "\r\nContent-Type: " + type +
                     "\r\nContent-Length: " + std::to_string(body.size()) +
                     "\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n" + body);
  }

  static void reply_json(int fd, int code, const Json& j) { reply(fd, code, "application/json; charset=utf-8", j.dump()); }

  static Json error_json(const std::string& e) {
    Json j = Json::object();
    j.set("ok", false);
    j.set("error", e);
    return j;
  }

  void serve_file(int fd, const std::string& path) {
    std::string p = path.substr(0, path.find('?'));
    if (p == "/") p = "/index.html";
    if (p.find("..") != std::string::npos) return reply(fd, 404, "text/plain", "not found");
    std::string data;
    if (!read_file(o.pub + p, data, 8u << 20)) return reply(fd, 404, "text/plain", "not found");
    auto ends = [&](const char* e) { return ends_with_icase(p, e); };
    std::string type = ends(".html") ? "text/html; charset=utf-8" : ends(".css") ? "text/css" : ends(".js")
                       ? "text/javascript" : ends(".png") ? "image/png" : ends(".svg") ? "image/svg+xml" : ends(".ico")
                       ? "image/x-icon" : ends(".webp") ? "image/webp" : ends(".json") ? "application/json"
                       : "application/octet-stream";
    reply(fd, 200, type, data);
  }

  void ask(int fd, const std::string& ip, const std::string& body) {
    Json in;
    if (!Json::parse(body, in) || !in["q"].is_string()) return reply_json(fd, 400, error_json("bad request"));
    std::string q = in["q"].str();
    if (trim(q).empty() || q.size() > 500) return reply_json(fd, 400, error_json("bad request"));
    {
      std::lock_guard<std::mutex> l(mu);
      if (today != day()) {
        today = day();
        per_ip.clear();
        tokens_today = 0;
      }
      if (tokens_today >= o.max_tokens_day) return reply_json(fd, 429, error_json("budget"));
      if (++per_ip[ip] > o.per_ip) return reply_json(fd, 429, error_json("limit"));
    }
    if (running.fetch_add(1) >= o.busy) {
      running.fetch_sub(1);
      return reply_json(fd, 503, error_json("busy"));
    }
    LlmConfig c = llm;  // cada pedido con su copia
    WebAnswer a = web_ask(c, o.db, q);
    running.fetch_sub(1);
    {
      std::lock_guard<std::mutex> l(mu);
      tokens_today += a.tokens_in + a.tokens_out;
    }
    write_log(q, a);
    reply_json(fd, a.ok ? 200 : 500, answer_json(a));
  }

  void handle(int fd, std::string peer) {
    timeval tv{15, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    std::string req;
    char buf[8192];
    size_t head_end = std::string::npos;
    while (head_end == std::string::npos && req.size() < 16384) {
      ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
      if (n <= 0) break;
      req.append(buf, (size_t)n);
      head_end = req.find("\r\n\r\n");
    }
    if (head_end == std::string::npos) {
      ::close(fd);
      return;
    }
    std::string head = req.substr(0, head_end);
    std::vector<std::string> lines = split(head, '\n');
    std::vector<std::string> first = split(trim(lines[0]), ' ');
    std::string method = first.size() > 0 ? first[0] : "", path = first.size() > 1 ? first[1] : "/";
    size_t length = 0;
    std::string fwd;
    for (size_t i = 1; i < lines.size(); ++i) {
      std::string l = trim(lines[i]);
      size_t colon = l.find(':');
      if (colon == std::string::npos) continue;
      std::string k = lower_ascii(trim(l.substr(0, colon))), v = trim(l.substr(colon + 1));
      if (k == "content-length") length = (size_t)std::atoll(v.c_str());
      else if (k == "x-forwarded-for") fwd = trim(v.substr(0, v.find(',')));
    }
    // Detrás de Caddy todo viene de 127.0.0.1: la IP de verdad la dice X-Forwarded-For.
    std::string ip = (peer == "127.0.0.1" || peer == "::1") && !fwd.empty() ? fwd : peer;
    std::string body = req.substr(head_end + 4);
    if (length > 4096) {
      reply(fd, 400, "text/plain", "too big");
      ::close(fd);
      return;
    }
    while (body.size() < length) {
      ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
      if (n <= 0) break;
      body.append(buf, (size_t)n);
    }
    if (method == "POST" && path == "/api/ask") ask(fd, ip, body);
    else if (method == "GET" && path == "/api/health") reply(fd, 200, "text/plain", "ok");
    else if (method == "GET") serve_file(fd, path);
    else reply(fd, 404, "text/plain", "not found");
    ::close(fd);
  }

  int run() {
    signal(SIGPIPE, SIG_IGN);
    llm = make_llm(o);
    if (llm.kind == LlmKind::None) {
      std::fprintf(stderr, "no LLM: give --ini or a key variable, and --model\n");
      return 2;
    }
    if (!file_info(o.db).exists) {
      std::fprintf(stderr, "no database %s (bicho-web build ...)\n", o.db.c_str());
      return 2;
    }
    open_log();
    int s = ::socket(AF_INET, SOCK_STREAM, 0);
    int one = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons((uint16_t)o.port);
    if (inet_pton(AF_INET, o.host.c_str(), &addr.sin_addr) != 1 || ::bind(s, (sockaddr*)&addr, sizeof(addr)) != 0 ||
        ::listen(s, 64) != 0) {
      std::fprintf(stderr, "can't listen on %s:%d\n", o.host.c_str(), o.port);
      return 1;
    }
    std::fprintf(stderr, "bicho-web on http://%s:%d  (db %s, model %s, public %s)\n", o.host.c_str(), o.port,
                 o.db.c_str(), o.model.c_str(), o.pub.c_str());
    for (;;) {
      sockaddr_in peer{};
      socklen_t len = sizeof(peer);
      int fd = ::accept(s, (sockaddr*)&peer, &len);
      if (fd < 0) continue;
      char ip[64] = "";
      inet_ntop(AF_INET, &peer.sin_addr, ip, sizeof(ip));
      std::thread([this, fd, p = std::string(ip)] { handle(fd, p); }).detach();
    }
  }
};

}  // namespace

int main(int argc, char** argv) {
  i18n_init("", "en");
  if (argc < 2) {
    std::fprintf(stderr,
                 "bicho-web build discogs_YYYYMMDD_masters.xml.gz web.db\n"
                 "bicho-web ask [--db web.db] [--ini bicho.ini] [--model p:m] \"request\"\n"
                 "bicho-web serve [--db web.db] [--ini bicho.ini] [--model p:m] [--port 8080] [--host 127.0.0.1]\n"
                 "                [--public dir] [--log web-log.db] [--per-ip 20] [--max-tokens-day 5000000] [--busy 8]\n");
    return 2;
  }
  std::string cmd = argv[1];
  Opts o = parse(argc, argv, 2);
  if (cmd == "build") return cmd_build(o);
  if (cmd == "ask") return cmd_ask(o);
  if (cmd == "serve") {
    Server s;
    s.o = o;
    return s.run();
  }
  std::fprintf(stderr, "unknown command: %s\n", cmd.c_str());
  return 2;
}
