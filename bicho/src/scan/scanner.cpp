#include "scan/scanner.h"
#include "scan/subsonic.h"

#include <algorithm>
#include <chrono>
#include <map>

#include "core/i18n.h"
#include "core/strutil.h"
#include "os/fs.h"
#include "scan/db.h"
#include "scan/foldername.h"
#include "scan/nfo.h"
#include "scan/tags.h"

namespace {

constexpr size_t kLogLines = 8;
constexpr int kBatchAlbums = 200;     // discos por transacción
// ...o lo que se leyó en este tiempo. Mientras la transacción está abierta nadie más puede escribir
// en el índice (el etiquetado, que corre a la par, espera hasta 10 s): con un disco lento, 200
// discos tardan minutos.
constexpr double kBatchMs = 1000;
constexpr double kNotifyMs = 50;

double now_ms() {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

const char* kDash = " \xE2\x80\x94 ";   // " — "
const char* kDot = " \xC2\xB7 ";        // " · "

// El valor más repetido (para los tags de un disco: artista, disco, género).
std::string majority(const std::vector<std::string>& vals, int* count = nullptr) {
  std::map<std::string, int> n;
  for (const std::string& v : vals)
    if (!v.empty()) ++n[v];
  std::string best;
  int bn = 0;
  for (const auto& p : n)
    if (p.second > bn) {
      best = p.first;
      bn = p.second;
    }
  if (count) *count = bn;
  return best;
}

// Elige el primer valor no vacío según la prioridad del plan (.nfo, carpeta, tags), pero si un tag
// dice lo mismo con otra escritura ("AS I LAY DYING" / "As_I_Lay_Dying" / "As I Lay Dying"),
// usa la del tag, que suele tener las mayúsculas y los apóstrofos bien.
std::string pick(std::initializer_list<std::string> by_priority, std::initializer_list<std::string> spellings) {
  std::string chosen;
  for (const std::string& c : by_priority)
    if (!c.empty()) {
      chosen = c;
      break;
    }
  if (chosen.empty()) return chosen;
  std::string n = norm_name(chosen);
  for (const std::string& s : spellings)
    if (!s.empty() && norm_name(s) == n) return s;
  return chosen;
}

std::string stem_of(const std::string& name) {
  size_t dot = name.rfind('.');
  return dot == std::string::npos ? name : name.substr(0, dot);
}

}  // namespace

int ScanStatus::percent() const {
  if (phase == Done) return 100;
  if (folders_total <= 0) return 0;
  return std::min(100, folders_done * 100 / folders_total);
}

std::string album_line(const AlbumInfo& a) {
  std::string s = a.artist.empty() ? "?" : a.artist;
  s += kDash;
  s += a.album.empty() ? path_name(a.rel_path.empty() ? a.root : a.rel_path) : a.album;
  if (a.year) s += " (" + std::to_string(a.year) + ")";
  if (!a.format.empty()) s += kDot + a.format;
  if (a.has_nfo) s += std::string(kDot) + ".nfo";
  return s;
}

std::string scan_summary(const ScanStatus& s) {
  std::string folders = num(s.folders_done);
  if (s.phase == ScanStatus::Cancelled) folders += " / " + num(s.folders_total);
  return t(s.phase == ScanStatus::Cancelled ? "scan.summary_cut" : "scan.summary_done",
           {{"folders", folders}, {"tracks", num(s.tracks)}, {"nfos", num(s.nfos)}}) +
         kDot + t("scan.errors", s.errors);
}

AlbumInfo read_album(const AlbumDir& dir, const std::string& root, std::vector<WalkError>* errors) {
  AlbumInfo a;
  a.root = root;
  path_under(dir.path, root, &a.rel_path);
  a.folder_mtime = dir.mtime;

  // Archivos: los de la carpeta y los de cada CD1/CD2.
  struct File { std::string rel, path; int disc; };
  std::vector<File> audio;
  std::string nfo_path;
  int64_t nfo_size = -1;
  auto collect = [&](const std::string& sub, int disc) {
    std::string p = sub.empty() ? dir.path : join_path(dir.path, sub);
    std::vector<DirEntry> es;
    std::string err;
    if (!list_dir(p, es, &err)) {
      if (errors) errors->push_back({p, err});
      return;
    }
    std::sort(es.begin(), es.end(), [](const DirEntry& x, const DirEntry& y) { return x.name < y.name; });
    for (const DirEntry& e : es) {
      if (e.is_dir) continue;
      std::string rel = sub.empty() ? e.name : join_path(sub, e.name);
      if (is_audio_file(e.name)) audio.push_back({rel, join_path(p, e.name), disc});
      else if (ends_with_icase(e.name, ".nfo") && e.size > nfo_size && e.size < (1 << 20)) {
        nfo_path = join_path(p, e.name);  // el más grande: suele ser el del disco y no el de un track
        nfo_size = e.size;
      }
    }
  };
  collect("", 0);
  for (size_t i = 0; i < dir.discs.size(); ++i) collect(dir.discs[i], (int)i + 1);

  // 1. .nfo
  NfoInfo nfo;
  if (!nfo_path.empty()) {
    std::string raw;
    if (read_file(nfo_path, raw, 1 << 20)) {
      a.nfo_text = nfo_decode(raw);
      a.has_nfo = true;
      nfo = nfo_parse(a.nfo_text);
    }
  }
  // 2. Nombre de la carpeta (y la de arriba, por si es "Artista\Disco").
  std::string parent = path_parent(dir.path);
  AlbumGuess fg = parse_folder_name(path_name(dir.path), parent.empty() ? "" : path_name(parent));
  // 3. Tags.
  std::vector<FileTags> tags;
  tags.reserve(audio.size());
  std::vector<std::string> t_albumartist, t_artist, t_album, t_genre, t_label, t_year, formats;
  for (const File& f : audio) {
    tags.push_back(read_tags(f.path));
    const FileTags& t = tags.back();
    formats.push_back(audio_format(f.rel));
    if (!t.ok) {
      if (errors) errors->push_back({f.path, ::t("scan.unreadable")});
      continue;
    }
    t_albumartist.push_back(t.album_artist);
    t_artist.push_back(t.artist);
    t_album.push_back(t.album);
    t_genre.push_back(t.genre);
    t_label.push_back(t.label);
    if (t.year) t_year.push_back(std::to_string(t.year));
  }
  int artist_votes = 0;
  std::string tag_aa = majority(t_albumartist), tag_artist = majority(t_artist, &artist_votes);
  std::string tag_album = majority(t_album), tag_genre = majority(t_genre), tag_label = majority(t_label);
  std::string tag_year = majority(t_year);
  // Muchos artistas distintos y sin "album artist": es un compilado, no hay un artista del disco
  // (no se inventa uno: queda lo que digan la carpeta o el .nfo, o nada).
  int with_artist = 0;
  for (const std::string& s : t_artist) with_artist += !s.empty();
  if (tag_aa.empty() && with_artist >= 4 && artist_votes * 2 < with_artist) tag_artist.clear();

  a.artist = pick({nfo.guess.artist, fg.artist, tag_aa, tag_artist}, {tag_aa, tag_artist, nfo.guess.artist});
  a.album = pick({nfo.guess.album, fg.album, tag_album}, {tag_album, nfo.guess.album});
  a.year = nfo.guess.year ? nfo.guess.year : fg.year ? fg.year : (tag_year.empty() ? 0 : std::stoi(tag_year));
  a.genre = !nfo.guess.genre.empty() ? nfo.guess.genre : tag_genre;
  a.label = !nfo.guess.label.empty() ? nfo.guess.label : tag_label;
  a.source = !nfo.guess.source.empty() ? nfo.guess.source : fg.source;
  a.format = majority(formats);

  // Temas.
  for (size_t i = 0; i < audio.size(); ++i) {
    const File& f = audio[i];
    const FileTags& t = tags[i];
    TrackGuess fn = parse_track_name(stem_of(path_name(f.rel)));
    TrackInfo tr;
    tr.rel_path = f.rel;
    tr.disc = f.disc ? f.disc : t.disc ? t.disc : fn.disc;
    tr.tracknum = t.track ? t.track : fn.tracknum;
    const NfoTrack* nt = nullptr;
    // El tracklist del .nfo solo sirve si es de un solo disco y tiene la misma cantidad de temas.
    if (dir.discs.empty() && nfo.tracks.size() == audio.size() && tr.tracknum >= 1 &&
        tr.tracknum <= (int)nfo.tracks.size())
      nt = &nfo.tracks[tr.tracknum - 1];
    tr.title = !t.title.empty() ? t.title : nt ? nt->title : fn.title;
    tr.artist = !t.artist.empty() ? t.artist : !fn.artist.empty() ? fn.artist : a.artist;
    // "as i lay dying" del nombre del archivo: si es el artista del disco, con su escritura.
    if (norm_name(tr.artist) == norm_name(a.artist)) tr.artist = a.artist;
    tr.duration_s = t.duration_s ? t.duration_s : nt ? nt->duration_s : 0;
    tr.genre = !t.genre.empty() ? t.genre : a.genre;
    a.tracks.push_back(tr);
  }
  std::stable_sort(a.tracks.begin(), a.tracks.end(), [](const TrackInfo& x, const TrackInfo& y) {
    if (x.disc != y.disc) return x.disc < y.disc;
    if (x.tracknum != y.tracknum) return x.tracknum < y.tracknum;
    return x.rel_path < y.rel_path;
  });
  return a;
}

RootPlan plan_roots(const std::vector<std::string>& paths, const std::vector<std::string>& roots) {
  RootPlan plan;
  plan.roots = roots;
  for (const std::string& p0 : paths) {
    std::string p = clean_path(p0);
    if (p.empty()) continue;
    std::string root;
    for (const std::string& r : plan.roots)
      if (path_under(p, r)) {
        root = r;
        break;
      }
    if (root.empty()) {
      // Raíz nueva. Las raíces viejas que quedan adentro pasan a ser parte de esta.
      std::vector<std::string> keep;
      for (const std::string& r : plan.roots) {
        if (path_under(r, p)) {
          plan.absorbed.push_back({r, p});
          for (ScanTarget& t : plan.targets)
            if (t.root == r) t.root = p;
        } else {
          keep.push_back(r);
        }
      }
      keep.push_back(p);
      plan.roots = keep;
      root = p;
    }
    bool dup = false;
    for (const ScanTarget& t : plan.targets) dup = dup || path_under(p, t.path);
    if (!dup) plan.targets.push_back({root, p});
  }
  return plan;
}

// --- Scanner -----------------------------------------------------------------------

Scanner::~Scanner() {
  cancel();
  wait();
}

bool Scanner::start(const std::string& db_path, const RootPlan& plan, std::function<void()> on_change) {
  if (busy()) return false;
  wait();
  db_path_ = db_path;
  plan_ = plan;
  on_change_ = std::move(on_change);
  cancel_ = false;
  {
    Lock l(mu_);
    st_ = ScanStatus();
    st_.phase = ScanStatus::Counting;
  }
  return thread_.start([this] { run(); });
}

void Scanner::cancel() { cancel_ = true; }
void Scanner::wait() { thread_.join(); }

ScanStatus Scanner::snapshot() {
  Lock l(mu_);
  return st_;
}

bool Scanner::busy() {
  Lock l(mu_);
  return st_.busy();
}

void Scanner::changed(bool force) {
  double t = now_ms();
  if (!force && t - last_notify_ < kNotifyMs) return;
  last_notify_ = t;
  if (on_change_) on_change_();
}

void Scanner::log(bool ok, const std::string& text) {
  // Con mu_ tomado.
  st_.log.push_back({ok, text});
  ++st_.log_total;
  if (st_.log.size() > kLogLines) st_.log.erase(st_.log.begin());
}

void Scanner::run() {
  double t0 = now_ms();
  auto finish = [&](ScanStatus::Phase ph, const std::string& err) {
    {
      Lock l(mu_);
      st_.phase = ph;
      st_.error = err;
      st_.current.clear();
      st_.current_album.clear();
      st_.seconds = (now_ms() - t0) / 1000;
    }
    changed(true);
  };

  Db db;
  std::string err;
  if (!db.open(db_path_, &err)) return finish(ScanStatus::Failed, ::t("db.open_failed", {{"error", err}}));

  // Raíces absorbidas por una nueva: se reescriben las rutas para no leer todo de nuevo.
  for (const auto& ab : plan_.absorbed) {
    std::string rel;
    path_under(ab.first, ab.second, &rel);
    db.move_root(ab.first, ab.second, rel);
  }

  // --- Pasada 1: contar ---
  struct Found { AlbumDir dir; size_t target; };
  std::vector<Found> found;
  std::vector<bool> walked(plan_.targets.size(), false);
  for (size_t ti = 0; ti < plan_.targets.size(); ++ti) {
    const ScanTarget& t = plan_.targets[ti];
    FileInfo fi = file_info(t.path);
    if (!fi.exists || !fi.is_dir) {
      Lock l(mu_);
      ++st_.errors;
      log(false, t.path + kDash + ::t(fi.exists ? "os.not_folder" : "os.not_found"));
      continue;
    }
    WalkCallbacks cb;
    cb.album = [&](const AlbumDir& d) {
      found.push_back({d, ti});
      {
        Lock l(mu_);
        st_.folders_total = (int)found.size();
      }
      changed();
    };
    cb.error = [&](const WalkError& e) {
      {
        Lock l(mu_);
        ++st_.errors;
        log(false, e.path + kDash + e.reason);
      }
      changed();
    };
    cb.visiting = [&](const std::string& p) {
      {
        Lock l(mu_);
        st_.current = p;
      }
      changed();
    };
    walked[ti] = walk_albums(t.path, cb, cancel_);
    if (cancel_) break;
  }
  if (cancel_) return finish(ScanStatus::Cancelled, "");

  // Lo que ya no está en el disco sale del índice.
  db.begin();
  int removed = 0;
  for (size_t ti = 0; ti < plan_.targets.size(); ++ti) {
    if (!walked[ti]) continue;
    const ScanTarget& t = plan_.targets[ti];
    std::vector<std::string> seen;
    for (const Found& f : found)
      if (f.target == ti) {
        std::string rel;
        path_under(f.dir.path, t.root, &rel);
        seen.push_back(rel);
      }
    std::string prefix;
    path_under(t.path, t.root, &prefix);
    removed += db.remove_missing(t.root, prefix, seen);
  }
  db.commit();

  // --- Pasada 2: leer ---
  {
    Lock l(mu_);
    st_.phase = ScanStatus::Reading;
    st_.removed = removed;
  }
  changed(true);
  std::vector<std::map<std::string, KnownAlbum>> known(plan_.targets.size());
  for (size_t ti = 0; ti < plan_.targets.size(); ++ti) {
    std::string prefix;
    path_under(plan_.targets[ti].path, plan_.targets[ti].root, &prefix);
    known[ti] = db.known_albums(plan_.targets[ti].root, prefix);
  }
  db.begin();
  int in_batch = 0;
  double batch_start = now_ms();
  for (const Found& f : found) {
    if (cancel_) break;
    const ScanTarget& t = plan_.targets[f.target];
    std::string rel;
    path_under(f.dir.path, t.root, &rel);
    auto k = known[f.target].find(rel_to_db(rel));
    if (k != known[f.target].end() && k->second.mtime == f.dir.mtime) {
      // Sin cambios desde el último escaneo.
      Lock l(mu_);
      ++st_.folders_done;
      ++st_.skipped;
      st_.tracks += k->second.tracks;
      st_.nfos += k->second.has_nfo;
      st_.current = f.dir.path;
      changed();
      continue;
    }
    {
      Lock l(mu_);
      st_.current = f.dir.path;
      AlbumGuess g = parse_folder_name(path_name(f.dir.path), path_name(path_parent(f.dir.path)));
      st_.current_album = (g.artist.empty() ? path_name(f.dir.path) : g.artist + kDash + g.album) +
                          (g.year ? " (" + std::to_string(g.year) + ")" : "");
    }
    changed();
    std::vector<WalkError> errs;
    AlbumInfo a = read_album(f.dir, t.root, &errs);
    bool saved = db.save_album(a);
    {
      Lock l(mu_);
      for (const WalkError& e : errs) log(false, e.path + kDash + e.reason);
      st_.errors += (int)errs.size();
      if (saved) {
        log(true, album_line(a));
        st_.tracks += (int)a.tracks.size();
        st_.nfos += a.has_nfo;
        ++st_.read;
      } else {
        ++st_.errors;
        log(false, f.dir.path + kDash + ::t("db.save_failed", {{"error", db.error()}}));
      }
      ++st_.folders_done;
    }
    changed();
    if (++in_batch >= kBatchAlbums || now_ms() - batch_start >= kBatchMs) {
      db.commit();
      db.begin();
      in_batch = 0;
      batch_start = now_ms();
    }
  }
  db.commit();
  db.remove_orphan_artists();
  // Un renglón por fuente: "C:\Musica — sin cambios" o "C:\Musica — 12 discos leídos".
  if (!plan_.targets.empty() && !cancel_) {
    std::string src;
    for (const ScanTarget& t : plan_.targets) src += (src.empty() ? "" : "; ") + t.path;
    Lock l(mu_);
    if (st_.read == 0 && removed == 0) log(true, ::t("scan.source_same", {{"source", src}}));
    else log(true, ::t("scan.source_read", {{"source", src}, {"n", num(st_.read)}}));
  }

  // --- Los servidores: se baja el catálogo entero ---
  for (const RemoteSource& r : plan_.remotes) {
    if (cancel_) break;
    {
      Lock l(mu_);
      st_.current = r.url;
    }
    changed(true);
    Subsonic sub;
    Subsonic::SyncResult res;
    bool counted = false;
    auto on_album = [&](int, int total, const std::string& line) {
      {
        Lock l(mu_);
        if (!counted) st_.folders_total += total;
        counted = true;
        ++st_.folders_done;
        ++st_.read;
        log(true, line);
      }
      changed();
    };
    bool ok = sub.connect(r.url, r.key, &err) && sub.sync(db, r.if_changed, cancel_, on_album, &res, &err);
    Lock l(mu_);
    if (ok) {
      st_.tracks += res.tracks;
      st_.removed += res.removed;
      if (res.skipped) log(true, ::t("scan.remote_same", {{"server", r.url}}));
      else log(true, ::t("scan.source_read", {{"source", r.url}, {"n", num(res.albums)}}));
    } else if (!cancel_) {
      ++st_.errors;
      st_.remote_error = err;
      log(false, r.url + kDash + err);
    }
  }
  finish(cancel_ ? ScanStatus::Cancelled : ScanStatus::Done, "");
}
