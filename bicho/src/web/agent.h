#pragma once
// El bicho web: un pedido ("haceme grindcore argentino de los 2000") → el LLM busca en web.db y arma una
// lista de videos de YouTube. Dos herramientas: sql (solo lectura) y playlist (los ids elegidos).
#include <atomic>
#include <functional>
#include <string>
#include <vector>

#include "llm/client.h"

struct WebTrack {
  std::string yt;      // el id del video (11 letras)
  std::string artist;  // el crédito del disco
  std::string title;   // el título del video
  std::string album;
  int year = 0, duration = 0;
};

// Un paso del bicho: qué herramienta usó, con qué, y qué le volvió (para el panel).
struct WebCall {
  std::string tool;    // songs, sql o playlist
  std::string note;    // lo que se le mostró al visitante
  std::string input;   // la consulta, o los filtros de songs en JSON
  std::string result;  // lo que le volvió (cortado)
  int rows = -1, ms = 0;
};

struct WebAnswer {
  bool ok = false;
  std::string text;    // lo que contesta el bicho (en el idioma del pedido)
  std::string title;   // el nombre de la lista
  std::vector<WebTrack> tracks;
  std::string error;
  int ms = 0, rounds = 0, tokens_in = 0, tokens_out = 0;
  std::string trace;   // las herramientas que usó y qué le devolvieron (para el log)
  std::vector<WebCall> calls;
};

// `step`: lo que va haciendo, para mostrarle al visitante mientras espera (lo escribe el modelo, en su idioma; si no
// escribió nada, los filtros de la búsqueda).
using WebStep = std::function<void(const std::string& note)>;

WebAnswer web_ask(LlmConfig& llm, const std::string& db_path, const std::string& request,
                  const std::atomic<bool>* cancel = nullptr, const WebStep& step = {});

// https://www.youtube.com/watch_videos?video_ids=a,b,c (hasta 50): YouTube la abre como una lista sin nombre.
std::string youtube_list_url(const std::vector<WebTrack>& tracks);

// Saca de `a.tracks` los temas que repiten uno anterior (otro video, edición o crédito del mismo tema). Lo decide el
// LLM con la lista numerada; devuelve cuántos sacó. web_ask ya lo hace al final.
int web_drop_repeats(LlmConfig& llm, WebAnswer& a, const std::atomic<bool>* cancel = nullptr);
