#include "scan/discogs.h"
#include "core/i18n.h"

#include <zlib.h>

#include <algorithm>
#include <cstdlib>
#include <map>
#include <set>
#include <unordered_map>

#include "core/strutil.h"
#include "os/fs.h"
#include "os/thread.h"

namespace {

const size_t kMaxRowsPerBand = 300;  // un artista con cientos de discos: alcanza para saber qué toca

// Texto de XML → UTF-8 (las entidades del volcado: &amp; &lt; &gt; &quot; &apos; &#NN; &#xNN;).
std::string xml_text(std::string_view s) {
  std::string out;
  out.reserve(s.size());
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] != '&') {
      out += s[i];
      continue;
    }
    size_t semi = s.find(';', i);
    if (semi == std::string_view::npos || semi - i > 10) {
      out += '&';
      continue;
    }
    std::string_view e = s.substr(i + 1, semi - i - 1);
    if (e == "amp") out += '&';
    else if (e == "lt") out += '<';
    else if (e == "gt") out += '>';
    else if (e == "quot") out += '"';
    else if (e == "apos") out += '\'';
    else if (!e.empty() && e[0] == '#') {
      bool hex = e.size() > 1 && (e[1] == 'x' || e[1] == 'X');
      uint32_t cp = (uint32_t)std::strtoul(std::string(e.substr(hex ? 2 : 1)).c_str(), nullptr, hex ? 16 : 10);
      if (cp) utf8_put(out, cp);
    } else {
      out += '&';
      continue;
    }
    i = semi;
  }
  return out;
}

// Lo que hay entre <tag> y </tag> desde `pos` (que queda después del cierre). Un <tag/> vacío no cuenta.
bool inner(std::string_view s, std::string_view tag, size_t& pos, std::string_view& out) {
  std::string open = "<" + std::string(tag) + ">", close = "</" + std::string(tag) + ">";
  size_t a = s.find(open, pos);
  if (a == std::string_view::npos) return false;
  a += open.size();
  size_t b = s.find(close, a);
  if (b == std::string_view::npos) return false;
  out = s.substr(a, b - a);
  pos = b + close.size();
  return true;
}

std::string first(std::string_view s, std::string_view tag) {
  size_t pos = 0;
  std::string_view v;
  return inner(s, tag, pos, v) ? xml_text(v) : std::string();
}

std::vector<std::string> list(std::string_view s, std::string_view block, std::string_view item) {
  std::vector<std::string> out;
  size_t pos = 0;
  std::string_view b, v;
  if (!inner(s, block, pos, b)) return out;
  pos = 0;
  while (inner(b, item, pos, v)) out.push_back(trim(xml_text(v)));
  return out;
}

std::string join(const std::vector<std::string>& v, const char* sep) {
  std::string out;
  for (const std::string& s : v) out += (out.empty() ? "" : sep) + s;
  return out;
}

// "Goregrind; Grindcore" de muchas filas → los más repetidos, con cuántas veces.
std::string top(const std::map<std::string, int>& counts, size_t n) {
  std::vector<std::pair<std::string, int>> v(counts.begin(), counts.end());
  std::stable_sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
  std::string out;
  for (size_t i = 0; i < v.size() && i < n; ++i)
    out += (out.empty() ? "" : ", ") + v[i].first + " " + std::to_string(v[i].second);
  return out;
}

// name="…" dentro de una etiqueta (con las entidades resueltas).
std::string attr(std::string_view tag, std::string_view name) {
  std::string key = " " + std::string(name) + "=\"";
  size_t a = tag.find(key);
  if (a == std::string_view::npos) return std::string();
  a += key.size();
  size_t b = tag.find('"', a);
  return b == std::string_view::npos ? std::string() : xml_text(tag.substr(a, b - a));
}

// Los de YouTube de un <videos>…</videos>:
// <video src="https://www.youtube.com/watch?v=XXXXXXXXXXX" duration="321" embed="true"><title>…</title>
// <description>…</description></video>
void parse_videos(std::string_view vs, std::vector<DiscogsVideo>& out) {
  size_t p = 0;
  while ((p = vs.find("<video ", p)) != std::string_view::npos) {
    size_t end = vs.find("</video>", p);
    if (end == std::string_view::npos) break;
    std::string_view v = vs.substr(p, end - p);
    p = end + 8;
    size_t gt = v.find('>');
    if (gt == std::string_view::npos) continue;
    std::string_view tag = v.substr(0, gt);
    size_t w = tag.find("watch?v=");
    if (w == std::string_view::npos || tag.find("youtube.com") == std::string_view::npos || w + 8 + 11 > tag.size())
      continue;
    DiscogsVideo dv;
    dv.yt = std::string(tag.substr(w + 8, 11));
    size_t d = tag.find("duration=\"");
    if (d != std::string_view::npos) dv.duration = std::atoi(std::string(tag.substr(d + 10, 8)).c_str());
    dv.title = trim(first(v, "title"));
    dv.official = v.find("Provided to YouTube by") != std::string_view::npos;
    out.push_back(std::move(dv));
  }
}

}  // namespace

std::string discogs_base_name(const std::string& name) {
  std::string n = trim(name);
  if (n.size() > 3 && n.back() == ')') {
    size_t open = n.rfind(" (");
    if (open != std::string::npos && open + 2 < n.size() - 1) {
      bool digits = true;
      for (size_t i = open + 2; i < n.size() - 1; ++i) digits = digits && n[i] >= '0' && n[i] <= '9';
      if (digits) n.resize(open);
    }
  }
  return n;
}

// El primer <artists> de `head`: los nombres tal cual, sus ids, y el crédito con sus uniones ("X & Y") si son
// varios. false si no hay ninguno.
static bool artists_of(std::string_view head, std::vector<std::string>& names, std::vector<int64_t>& ids,
                       std::string& credit_out) {
  size_t pos = 0;
  std::string_view arts, a;
  if (!inner(head, "artists", pos, arts)) return false;
  pos = 0;
  std::string credit;
  while (inner(arts, "artist", pos, a)) {
    std::string name = first(a, "name");
    if (name.empty()) continue;
    names.push_back(name);
    ids.push_back(std::atoll(first(a, "id").c_str()));
    std::string j = trim(first(a, "join"));
    credit += discogs_base_name(name);
    if (j == ",") credit += ", ";
    else if (!j.empty()) credit += " " + j + " ";
    else credit += " ";
  }
  if (names.empty()) return false;
  if (names.size() > 1) credit_out = trim(credit);
  return true;
}

bool discogs_parse_master(std::string_view xml, DiscogsMaster& m, bool videos) {
  m = DiscogsMaster();
  // <master id="113">
  size_t q = xml.find("id=\"");
  if (q != std::string_view::npos && q < 20) m.id = std::atoll(std::string(xml.substr(q + 4, 20)).c_str());
  // Los videos traen sus propios <title>: se mira solo lo de antes.
  size_t vid = xml.find("<videos");
  std::string_view head = vid == std::string_view::npos ? xml : xml.substr(0, vid);
  if (!artists_of(head, m.artists, m.artist_ids, m.credit)) return false;
  m.year = std::atoi(first(head, "year").c_str());
  m.title = trim(first(head, "title"));
  m.genres = list(head, "genres", "genre");
  m.styles = list(head, "styles", "style");
  if (videos && vid != std::string_view::npos) parse_videos(xml.substr(vid), m.videos);
  return true;
}

bool discogs_parse_release(std::string_view xml, DiscogsRelease& r) {
  r = DiscogsRelease();
  // <release id="1" status="Accepted">
  size_t q = xml.find("id=\"");
  if (q != std::string_view::npos && q < 20) r.id = std::atoll(std::string(xml.substr(q + 4, 20)).c_str());
  // Lo del disco va antes de la lista de temas (que trae sus propios <title> y <artists>).
  size_t cut = std::min(xml.find("<tracklist"), xml.find("<videos"));
  std::string_view head = cut == std::string_view::npos ? xml : xml.substr(0, cut);
  if (!artists_of(head, r.artists, r.artist_ids, r.credit)) return false;
  r.title = trim(first(head, "title"));
  r.country = trim(first(head, "country"));
  r.year = std::atoi(first(head, "released").substr(0, 4).c_str());
  r.genres = list(head, "genres", "genre");
  r.styles = list(head, "styles", "style");
  // <master_id is_main_release="true">1660109</master_id>
  size_t mi = head.find("<master_id");
  if (mi != std::string_view::npos) {
    size_t gt = head.find('>', mi);
    if (gt != std::string_view::npos) {
      r.main = head.substr(mi, gt - mi).find("\"true\"") != std::string_view::npos;
      r.master_id = std::atoll(std::string(head.substr(gt + 1, 20)).c_str());
    }
  }
  // <labels><label name="Svek" catno="SK032" id="5"/></labels>, <formats><format name="Vinyl" …>
  auto names = [&](std::string_view block, std::string_view item, std::vector<std::string>& out) {
    size_t pos = 0;
    std::string_view b;
    if (!inner(head, block, pos, b)) return;
    std::string open = "<" + std::string(item) + " ";
    for (size_t p = 0; (p = b.find(open, p)) != std::string_view::npos; p += open.size()) {
      size_t gt = b.find('>', p);
      std::string n = trim(attr(b.substr(p, gt == std::string_view::npos ? b.size() - p : gt - p), "name"));
      if (!n.empty() && std::find(out.begin(), out.end(), n) == out.end()) out.push_back(n);
    }
  };
  names("labels", "label", r.labels);
  names("formats", "format", r.formats);
  size_t vid = xml.find("<videos");
  if (vid != std::string_view::npos) parse_videos(xml.substr(vid), r.videos);
  return true;
}

bool discogs_parse_artist(std::string_view xml, DiscogsArtist& a) {
  a = DiscogsArtist();
  a.id = std::atoll(first(xml, "id").c_str());
  // El nombre es el primer <name> (los de alias e integrantes vienen después, con id="…").
  a.name = trim(first(xml, "name"));
  if (a.id <= 0 || a.name.empty()) return false;
  a.profile = trim(first(xml, "profile"));
  size_t pos = 0;
  std::string_view ms;
  if (inner(xml, "members", pos, ms)) {
    // <members><name id="26">Alexi Delano</name>…</members>
    for (size_t p = 0; (p = ms.find("<name id=\"", p)) != std::string_view::npos;) {
      size_t gt = ms.find('>', p), end = ms.find("</name>", p);
      if (gt == std::string_view::npos || end == std::string_view::npos) break;
      a.member_ids.push_back(std::atoll(std::string(ms.substr(p + 10, 20)).c_str()));
      a.members.push_back(trim(xml_text(ms.substr(gt + 1, end - gt - 1))));
      p = end + 7;
    }
  }
  return true;
}

std::vector<std::string> discogs_lines(const std::vector<DiscogsRow>& rows, const std::vector<std::string>& albums) {
  // Los títulos de los discos del usuario ("Shift (2004) · Grindcore · Relapse" → "shift").
  std::set<std::string> mine;
  for (const std::string& l : albums) {
    if (starts_with(l, "on the compilation")) continue;
    size_t cut = std::min(l.find(" ("), l.find(" \xC2\xB7 "));
    mine.insert(norm_name(l.substr(0, cut)));
  }
  struct Group {
    std::string name;
    int count = 0, from = 0, to = 0;
    std::map<std::string, int> styles, genres;
    std::vector<std::string> match, other;
  };
  std::map<std::string, Group> groups;
  for (const DiscogsRow& r : rows) {
    Group& g = groups[r.dname];
    g.name = r.dname;
    ++g.count;
    if (r.year) {
      g.from = g.from ? std::min(g.from, r.year) : r.year;
      g.to = std::max(g.to, r.year);
    }
    for (const std::string& s : split(r.styles, ';'))
      if (!trim(s).empty()) ++g.styles[trim(s)];
    for (const std::string& s : split(r.genres, ';'))
      if (!trim(s).empty()) ++g.genres[trim(s)];
    std::string t = r.title + (r.year ? " (" + std::to_string(r.year) + ")" : "");
    (mine.count(norm_name(r.title)) ? g.match : g.other).push_back(t);
  }
  std::vector<Group*> order;
  for (auto& kv : groups) order.push_back(&kv.second);
  // Primero los que tienen discos que el usuario tiene; después los de más discos.
  std::stable_sort(order.begin(), order.end(), [](const Group* a, const Group* b) {
    if (a->match.size() != b->match.size()) return a->match.size() > b->match.size();
    return a->count > b->count;
  });
  std::vector<std::string> out;
  for (size_t i = 0; i < order.size() && i < 5; ++i) {
    const Group& g = *order[i];
    std::string l = g.name + ": " + std::to_string(g.count) + (g.count == 1 ? " release" : " releases");
    if (g.from) l += " " + std::to_string(g.from) + (g.to != g.from ? "-" + std::to_string(g.to) : "");
    if (!g.styles.empty()) l += " \xC2\xB7 styles: " + top(g.styles, 5);
    if (!g.genres.empty()) l += " \xC2\xB7 genres: " + top(g.genres, 3);
    std::vector<std::string> t = g.match;
    if (t.size() > 4) t.resize(4);
    for (size_t k = 0; k < g.other.size() && t.size() < 5; ++k) t.push_back(g.other[k]);
    if (!g.match.empty()) l += " \xC2\xB7 same titles as the user's albums";
    if (!t.empty()) l += " \xC2\xB7 e.g. " + join(t, "; ");
    out.push_back(l);
  }
  return out;
}

bool discogs_each(const std::string& gz_path, const std::atomic<bool>* cancel,
                  const std::function<void(std::string_view xml)>& each,
                  const std::function<void(int64_t bytes, int64_t total)>& progress, std::string* err,
                  const std::string& tag) {
  auto fail = [&](const std::string& e) {
    if (err) *err = e;
    return false;
  };
  const std::string open = "<" + tag, close = "</" + tag + ">";
  const size_t ol = open.size();
  int64_t total = file_info(gz_path).size, bytes = 0;
  FileReader f;
  if (!f.open(gz_path)) return fail(::t("common.open_failed", {{"path", gz_path}}));
  z_stream zs = {};
  if (inflateInit2(&zs, 16 + MAX_WBITS) != Z_OK) return fail(::t("discogs.zlib"));
  std::vector<char> in(1 << 18), outbuf(1 << 20);
  std::string buf;   // lo descomprimido que todavía no se leyó
  size_t scan = 0;   // desde dónde buscar el próximo <master
  int64_t next_report = 0;
  bool eof = false, ok = true;
  std::string error;
  while (ok) {
    if (cancel && *cancel) {
      inflateEnd(&zs);
      return fail("cancelado");
    }
    if (zs.avail_in == 0 && !eof) {
      long n = f.read(in.data(), in.size());
      if (n < 0) {
        error = ::t("common.read_failed", {{"path", gz_path}});
        ok = false;
        break;
      }
      if (n == 0) eof = true;
      zs.next_in = (Bytef*)in.data();
      zs.avail_in = (uInt)n;
      bytes += n;
    }
    if (zs.avail_in == 0 && eof) break;
    zs.next_out = (Bytef*)outbuf.data();
    zs.avail_out = (uInt)outbuf.size();
    int rc = inflate(&zs, Z_NO_FLUSH);
    if (rc == Z_STREAM_END) {
      inflateReset(&zs);  // un .gz puede tener varios miembros seguidos
    } else if (rc != Z_OK && rc != Z_BUF_ERROR) {
      error = ::t("discogs.broken", {{"error", zs.msg ? zs.msg : "zlib"}});
      ok = false;
      break;
    }
    buf.append(outbuf.data(), outbuf.size() - zs.avail_out);
    // Los <tag>…</tag> completos que ya llegaron.
    for (;;) {
      size_t a = buf.find(open, scan);
      while (a != std::string::npos && a + ol < buf.size() && buf[a + ol] != ' ' && buf[a + ol] != '>')
        a = buf.find(open, a + ol);  // <masters> no
      if (a == std::string::npos || a + ol >= buf.size()) {
        scan = buf.size() > ol + 1 ? buf.size() - ol - 1 : 0;
        break;
      }
      size_t b = buf.find(close, a);
      if (b == std::string::npos) {
        scan = a;
        break;
      }
      each(std::string_view(buf).substr(a, b - a));
      scan = b + close.size();
    }
    if (scan > (1u << 20)) {
      buf.erase(0, scan);
      scan = 0;
    }
    if (bytes >= next_report) {
      next_report = bytes + (4 << 20);
      if (progress) progress(bytes, total);
    }
  }
  inflateEnd(&zs);
  if (!ok) return fail(error);
  if (progress) progress(bytes, total);
  return true;
}

bool discogs_import(const std::string& gz_path, Db& db, bool only_new, const std::atomic<bool>* cancel,
                    const std::function<void(const DiscogsProgress&)>& progress, DiscogsProgress* out,
                    std::string* err) {
  auto fail = [&](const std::string& e) {
    if (err) *err = e;
    return false;
  };
  DiscogsProgress p;
  p.total = file_info(gz_path).size;
  std::vector<std::pair<int64_t, std::string>> bands = db.band_names(only_new);
  p.bands = (int)bands.size();
  if (bands.empty()) {
    if (out) *out = p;
    return true;
  }
  std::unordered_map<std::string, std::vector<int64_t>> by_norm;
  for (const auto& b : bands) {
    std::string n = norm_name(b.second);
    if (!n.empty()) by_norm[n].push_back(b.first);
  }
  std::vector<std::pair<int64_t, DiscogsRow>> rows;
  std::unordered_map<int64_t, size_t> per_band;

  auto take = [&](std::string_view xml) {
    ++p.masters;
    DiscogsMaster m;
    if (!discogs_parse_master(xml, m)) return;
    std::set<int64_t> hit;
    auto match = [&](const std::string& dname, const std::string& key) {
      auto it = by_norm.find(norm_name(key));
      if (it == by_norm.end()) return;
      for (int64_t id : it->second) {
        if (!hit.insert(id).second || per_band[id] >= kMaxRowsPerBand) continue;
        ++per_band[id];
        DiscogsRow r;
        r.dname = dname;
        r.year = m.year;
        r.title = m.title;
        r.genres = join(m.genres, "; ");
        r.styles = join(m.styles, "; ");
        rows.push_back({id, std::move(r)});
        ++p.matched;
      }
    };
    for (const std::string& a : m.artists) match(a, discogs_base_name(a));
    if (!m.credit.empty()) match(m.credit, m.credit);
  };
  auto report = [&](int64_t bytes, int64_t) {
    p.bytes = bytes;
    if (progress) progress(p);
  };
  if (!discogs_each(gz_path, cancel, take, report, err)) return false;
  if (p.masters == 0) return fail(::t("discogs.not_masters"));
  std::vector<int64_t> checked;
  for (const auto& b : bands) checked.push_back(b.first);
  bool saved = false;
  for (int k = 0; k < 120 && !saved; ++k) {  // el escáner puede estar escribiendo a la vez
    saved = db.save_discogs(rows, checked, !only_new);
    if (!saved && !(cancel && *cancel) && k < 119) sleep_ms(500);
  }
  if (!saved) return fail(::t("db.save_failed", {{"error", db.error()}}));
  db.set_meta("discogs_dump", absolute_path(gz_path));
  if (progress) progress(p);
  if (out) *out = p;
  return true;
}

std::string discogs_find_dump(Db& db, const std::string& db_path) {
  std::string saved = db.meta("discogs_dump");
  if (!saved.empty() && file_info(saved).exists) return saved;
  std::vector<std::string> dirs = {exe_dir(), path_parent(db_path), data_dir()};
  std::string best;
  for (const std::string& d : dirs) {
    if (d.empty()) continue;
    std::vector<DirEntry> es;
    if (!list_dir(d, es)) continue;
    for (const DirEntry& e : es) {
      std::string n = lower_ascii(e.name);
      if (!e.is_dir && starts_with(n, "discogs_") && n.find("masters") != std::string::npos &&
          ends_with_icase(n, ".xml.gz")) {
        std::string full = join_path(d, e.name);
        if (best.empty() || path_name(full) > path_name(best)) best = full;  // la fecha va en el nombre
      }
    }
  }
  return best;
}
