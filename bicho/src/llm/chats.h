#pragma once
// Los chats guardados en bicho.db: la columna izquierda y cada conversación.
// Cada mensaje es una fila: 'user', 'bicho' (markup) o 'lista' (la lista de temas, en JSON).
#include <cstdint>
#include <string>
#include <vector>

#include "scan/db.h"
#include "ui/conversation.h"

struct ChatRow {
  int64_t id = 0;
  std::string title;
  int64_t updated_at = 0;
  bool pinned = false;
};

class ChatStore {
 public:
  bool open(const std::string& db_path, std::string* err = nullptr);
  bool is_open() const { return db_.is_open(); }

  std::vector<ChatRow> list();                 // los fijados primero; después, el más reciente primero
  bool set_pinned(int64_t chat, bool pinned);
  int64_t create(const std::string& title);    // 0 si falla
  bool rename(int64_t chat, const std::string& title);
  bool remove(int64_t chat);
  // Guarda el mensaje y le pone m.db_id.
  bool add(int64_t chat, Message& m);
  bool remove_messages(const std::vector<int64_t>& ids);  // borrar un pedido con su respuesta, o rehacerlo
  bool set_mode(int64_t msg_id, int mode);     // reemplazar (0) / encolar (1), la última que se usó
  bool set_tracks(const Message& m);           // la lista de un mensaje ya guardado, si cambió
  // Lo último que se le mandó al reproductor (los paths, en orden): para saber cuál lista suena al reabrir.
  bool set_sent(const std::vector<std::string>& paths);
  bool sent(std::vector<std::string>& paths);  // false: nunca se guardó
  std::vector<Message> load(int64_t chat);

 private:
  Db db_;
};

// El título de un chat nuevo: el pedido tal cual, sin tocar nada.
std::string chat_title_from(const std::string& request);
