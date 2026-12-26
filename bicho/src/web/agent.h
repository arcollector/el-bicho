#pragma once
// The web bicho: a request ("2000s Argentine grindcore") -> the LLM searches web.db and builds a
// list of YouTube videos. Tools: songs, sql (read-only) and playlist (the chosen ids).
#include <atomic>
#include <functional>
#include <string>
#include <vector>

#include "llm/client.h"

struct WebTrack {
  std::string yt;      // the video id (11 characters)
  std::string artist;  // the record's credit
  std::string title;   // the video title
  std::string album;
  int year = 0, duration = 0;
};

// One step of the bicho: which tool it used, with what, and what came back (for the panel).
struct WebCall {
  std::string tool;    // songs, sql or playlist
  std::string note;    // what the visitor was shown
  std::string input;   // the query, or the songs filters as JSON
  std::string result;  // what came back (truncated)
  int rows = -1, ms = 0;
};

struct WebAnswer {
  bool ok = false;
  std::string text;    // the bicho's answer (in the request's language)
  std::string title;   // the playlist name
  std::vector<WebTrack> tracks;
  std::string error;
  int ms = 0, rounds = 0, tokens_in = 0, tokens_out = 0;
  std::string trace;   // the tools it used and what they returned (for the log)
  std::vector<WebCall> calls;
};

// `step`: what it is doing, shown to the visitor while they wait (the model writes it, in their language; if it
// wrote nothing, the search filters). `page_lang`: the language code picked on the page, or empty.
using WebStep = std::function<void(const std::string& note)>;

WebAnswer web_ask(LlmConfig& llm, const std::string& db_path, const std::string& request,
                  const std::atomic<bool>* cancel = nullptr, const WebStep& step = {},
                  const std::string& page_lang = "");

// https://www.youtube.com/watch_videos?video_ids=a,b,c (up to 50): YouTube opens it as an untitled playlist.
std::string youtube_list_url(const std::vector<WebTrack>& tracks);

// Drops from `a.tracks` the songs that repeat an earlier one (another video, edition or credit). The LLM decides,
// with the numbered list; returns how many it dropped. web_ask already does it at the end.
int web_drop_repeats(LlmConfig& llm, WebAnswer& a, const std::atomic<bool>* cancel = nullptr);
