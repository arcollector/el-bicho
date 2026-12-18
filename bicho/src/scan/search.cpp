#include "scan/search.h"

#include <algorithm>
#include <map>
#include <unordered_map>

#include "core/strutil.h"

namespace {

constexpr int kTriBuckets = 1 << 16;
constexpr float kWordMin = 0.6f;     // dos palabras "son la misma" desde acá
constexpr float kArtistMin = 0.75f;  // un artista "aparece en el pedido" desde acá

std::vector<std::string> words_of(const std::string& norm) {
  std::vector<std::string> w;
  for (std::string& s : split(norm, ' '))
    if (!s.empty()) w.push_back(s);
  return w;
}

// Trigramas de cada palabra con bordes ("  a", " ab", "abc", ...), como hash en kTriBuckets.
std::vector<int> trigrams(const std::string& norm) {
  std::vector<int> out;
  for (const std::string& w : words_of(norm)) {
    std::string p = "  " + w + " ";
    for (size_t i = 0; i + 3 <= p.size(); ++i) {
      unsigned h = ((unsigned char)p[i] * 31u + (unsigned char)p[i + 1]) * 31u + (unsigned char)p[i + 2];
      out.push_back((int)(h % kTriBuckets));
    }
  }
  std::sort(out.begin(), out.end());
  out.erase(std::unique(out.begin(), out.end()), out.end());
  return out;
}

float word_sim(const std::string& a, const std::string& b) {
  if (a == b) return 1;
  size_t n = std::max(a.size(), b.size());
  if (n == 0) return 0;
  // Una palabra cortada ("scream" / "screams", "dyin" / "dying") vale casi como entera.
  if (std::min(a.size(), b.size()) >= 4 && (a.rfind(b, 0) == 0 || b.rfind(a, 0) == 0)) return 0.9f;
  float s = 1.0f - (float)levenshtein(a, b) / (float)n;
  // Palabras cortas: una letra cambiada ya es otra palabra ("of" / "on").
  if (n <= 3 && s < 1) return 0;
  return s;
}

// Cuánto de `name` aparece en `q` (palabra por palabra, la mejor de q que no se usó todavía).
// Pondera por largo de palabra. `used` marca las palabras de q que se tomaron.
float cover(const std::vector<std::string>& name, const std::vector<std::string>& q, std::vector<bool>& used) {
  float got = 0, total = 0;
  for (const std::string& w : name) {
    total += (float)w.size();
    int best = -1;
    float bs = 0;
    for (size_t i = 0; i < q.size(); ++i) {
      if (used[i]) continue;
      float s = word_sim(w, q[i]);
      if (s > bs) {
        bs = s;
        best = (int)i;
      }
    }
    if (best >= 0 && bs >= kWordMin) {
      used[best] = true;
      got += bs * (float)w.size();
    }
  }
  return total > 0 ? got / total : 0;
}

// Parecido entre un título y lo que queda del pedido: que el pedido esté en el título pesa más
// que el revés ("terror rises" contra "Terror Rises (Live)").
float title_match(const std::vector<std::string>& title, const std::vector<std::string>& rest) {
  if (title.empty() || rest.empty()) return 0;
  std::vector<bool> u1(rest.size(), false), u2(title.size(), false);
  float a = cover(rest, title, u2);   // del pedido, cuánto está en el título
  float b = cover(title, rest, u1);   // del título, cuánto está en el pedido
  return 0.7f * a + 0.3f * b;
}

std::vector<int> candidates(const std::vector<std::vector<int>>& index, const std::string& qnorm, size_t max,
                            int min_shared) {
  std::unordered_map<int, int> count;
  for (int t : trigrams(qnorm))
    for (int id : index[t]) ++count[id];
  std::vector<std::pair<int, int>> v;
  for (const auto& p : count)
    if (p.second >= min_shared) v.push_back({p.second, p.first});
  std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.first > b.first || (a.first == b.first && a.second < b.second); });
  std::vector<int> out;
  for (size_t i = 0; i < v.size() && i < max; ++i) out.push_back(v[i].second);
  return out;
}

}  // namespace

int levenshtein(const std::string& a, const std::string& b) {
  std::vector<int> prev(b.size() + 1), cur(b.size() + 1);
  for (size_t j = 0; j <= b.size(); ++j) prev[j] = (int)j;
  for (size_t i = 1; i <= a.size(); ++i) {
    cur[0] = (int)i;
    for (size_t j = 1; j <= b.size(); ++j) {
      int sub = prev[j - 1] + (a[i - 1] == b[j - 1] ? 0 : 1);
      cur[j] = std::min({prev[j] + 1, cur[j - 1] + 1, sub});
    }
    std::swap(prev, cur);
  }
  return prev[b.size()];
}

void Searcher::build(const Library& lib) {
  lib_ = &lib;
  artists_.clear();
  artist_tri_.assign(kTriBuckets, {});
  title_tri_.assign(kTriBuckets, {});
  std::map<std::string, int> by_norm;
  auto artist_id = [&](const std::string& name, const std::string& norm) {
    auto it = by_norm.find(norm);
    if (it != by_norm.end()) return it->second;
    Artist a;
    a.name = name;
    a.norm = norm;
    a.words = words_of(norm);
    artists_.push_back(a);
    by_norm[norm] = (int)artists_.size() - 1;
    return (int)artists_.size() - 1;
  };
  for (size_t i = 0; i < lib.albums.size(); ++i) {
    const LibAlbum& al = lib.albums[i];
    if (!al.norm_artist.empty()) artists_[artist_id(al.artist, al.norm_artist)].albums.push_back((int)i);
  }
  for (size_t i = 0; i < lib.tracks.size(); ++i) {
    const LibTrack& t = lib.tracks[i];
    const LibAlbum& al = lib.albums[t.album];
    if (!t.norm_artist.empty() && t.norm_artist != al.norm_artist)
      artists_[artist_id(t.artist, t.norm_artist)].tracks.push_back((int)i);
    for (int tri : trigrams(t.norm_title)) title_tri_[tri].push_back((int)i);
  }
  for (size_t i = 0; i < artists_.size(); ++i)
    for (int tri : trigrams(artists_[i].norm)) artist_tri_[tri].push_back((int)i);
}

std::vector<std::string> Searcher::artist_names() const {
  std::vector<std::string> out;
  for (const Artist& a : artists_) out.push_back(a.name);
  return out;
}

ArtistMatch Searcher::find_artist(const std::string& name) const {
  ArtistMatch best;
  if (!lib_) return best;
  std::string qn = norm_name(name);
  std::vector<std::string> q = words_of(qn);
  if (q.empty()) return best;
  int best_i = -1;
  for (int ai : candidates(artist_tri_, qn, 300, 1)) {
    const Artist& a = artists_[ai];
    float s;
    if (a.norm == qn) {
      s = 1;
    } else {
      // En las dos direcciones: "Killswitch" no es "Killswitch Engage", ni al revés.
      std::vector<bool> u1(q.size(), false), u2(a.words.size(), false);
      s = 0.5f * (cover(a.words, q, u1) + cover(q, a.words, u2));
    }
    if (s > best.score) {
      best.score = s;
      best_i = ai;
    }
  }
  if (best_i < 0 || best.score < 0.8f) return ArtistMatch();
  const Artist& a = artists_[best_i];
  // Si es el mismo artista que otro nombre de la colección (artist_same), van todos sus temas, con el
  // nombre que queda.
  int band = !a.albums.empty() ? lib_->albums[a.albums[0]].band : !a.tracks.empty() ? lib_->tracks[a.tracks[0]].band : -1;
  if (band >= 0 && !lib_->bands[band].aliases.empty()) {
    best.name = lib_->bands[band].name;
    for (const LibAlbum& al : lib_->albums)
      if (al.band == band) best.tracks.insert(best.tracks.end(), al.tracks.begin(), al.tracks.end());
    for (size_t t = 0; t < lib_->tracks.size(); ++t)
      if (lib_->tracks[t].band == band && lib_->albums[lib_->tracks[t].album].band != band) best.tracks.push_back((int)t);
    return best;
  }
  best.name = a.name;
  for (int al : a.albums)
    for (int t : lib_->albums[al].tracks) best.tracks.push_back(t);
  for (int t : a.tracks) best.tracks.push_back(t);
  return best;
}

SearchResult Searcher::search(const std::string& query) const {
  SearchResult best;
  if (!lib_ || lib_->empty()) return best;
  const Library& lib = *lib_;
  std::string qn = norm_name(query);
  std::vector<std::string> q = words_of(qn);
  if (q.empty()) return best;
  size_t qlen = 0;
  for (const std::string& w : q) qlen += w.size();

  // 1. Artistas que aparecen en el pedido; lo que sobra se busca en sus temas y discos.
  for (int ai : candidates(artist_tri_, qn, 300, 2)) {
    const Artist& a = artists_[ai];
    std::vector<bool> used(q.size(), false);
    float sa = cover(a.words, q, used);
    if (sa < kArtistMin) continue;
    std::vector<std::string> rest;
    size_t alen = 0;
    for (size_t i = 0; i < q.size(); ++i) {
      if (used[i]) alen += q[i].size();
      else rest.push_back(q[i]);
    }
    auto combine = [&](float s_rest) {
      return (sa * (float)alen + s_rest * (float)(qlen - alen)) / (float)qlen;
    };
    std::vector<int> artist_tracks;
    for (int al : a.albums)
      for (int t : lib.albums[al].tracks) artist_tracks.push_back(t);
    for (int t : a.tracks) artist_tracks.push_back(t);

    if (rest.empty()) {
      if (sa > best.score) {
        best = SearchResult();
        best.kind = SearchResult::Artist;
        best.score = sa;
        best.artist = a.name;
        best.tracks = artist_tracks;
      }
      continue;
    }
    for (int t : artist_tracks) {
      float s = combine(title_match(words_of(lib.tracks[t].norm_title), rest));
      if (s > best.score + 1e-4f) {
        best = SearchResult();
        best.kind = SearchResult::Track;
        best.score = s;
        best.track = t;
        best.album = lib.tracks[t].album;
        best.artist = a.name;
        best.tracks = {t};
      }
    }
    for (int al : a.albums) {
      // Un disco gana a un tema solo si se parece más (con el mismo puntaje, el tema).
      float s = combine(title_match(words_of(lib.albums[al].norm_album), rest));
      if (s > best.score + 0.02f) {
        best = SearchResult();
        best.kind = SearchResult::Album;
        best.score = s;
        best.album = al;
        best.artist = a.name;
        best.tracks = lib.albums[al].tracks;
      }
    }
    // Si lo que sobra no es nada de este artista, igual vale el artista (con menos puntaje).
    float only_artist = sa * (float)alen / (float)qlen;
    if (best.kind == SearchResult::None || only_artist > best.score) {
      if (only_artist > best.score) {
        best = SearchResult();
        best.kind = SearchResult::Artist;
        best.score = only_artist;
        best.artist = a.name;
        best.tracks = artist_tracks;
      }
    }
  }

  // 2. Sin artista: el pedido es un título de tema o de disco.
  for (int t : candidates(title_tri_, qn, 300, 2)) {
    float s = title_match(words_of(lib.tracks[t].norm_title), q) * 0.95f;  // el artista desempata
    if (s > best.score + 1e-4f) {
      best = SearchResult();
      best.kind = SearchResult::Track;
      best.score = s;
      best.track = t;
      best.album = lib.tracks[t].album;
      best.artist = lib.tracks[t].artist.empty() ? lib.albums[best.album].artist : lib.tracks[t].artist;
      best.tracks = {t};
    }
  }
  for (size_t al = 0; al < lib.albums.size(); ++al) {
    float s = title_match(words_of(lib.albums[al].norm_album), q) * 0.95f;
    if (s > best.score + 0.02f) {
      best = SearchResult();
      best.kind = SearchResult::Album;
      best.score = s;
      best.album = (int)al;
      best.artist = lib.albums[al].artist;
      best.tracks = lib.albums[al].tracks;
    }
  }
  if (best.score < 0.5f) return SearchResult();
  return best;
}
