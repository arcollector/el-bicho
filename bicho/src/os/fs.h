#pragma once
// Archivos y carpetas. Todas las rutas van en UTF-8; en Windows se pasan a UTF-16 adentro,
// así que andan los acentos y la ñ (R8). Una implementación por sistema: win32/fs_win32.cpp y
// posix/fs_posix.cpp.
#include <cstdint>
#include <string>
#include <vector>

#ifdef _WIN32
constexpr char kPathSep = '\\';
#else
constexpr char kPathSep = '/';
#endif

struct DirEntry {
  std::string name;
  bool is_dir = false;
  bool is_link = false;   // symlink o junction: el escáner no los sigue (evita ciclos)
  bool hidden = false;    // atributo oculto o de sistema (Windows)
  int64_t size = 0;
  int64_t mtime = 0;      // segundos desde 1970
};

struct FileInfo {
  bool exists = false;
  bool is_dir = false;
  int64_t size = 0;
  int64_t mtime = 0;
};

// Lista una carpeta (sin "." ni ".."). Si falla, `err` dice por qué en castellano.
bool list_dir(const std::string& path, std::vector<DirEntry>& out, std::string* err = nullptr);
FileInfo file_info(const std::string& path);
// Lee hasta `max` bytes.
bool read_file(const std::string& path, std::string& out, size_t max = (size_t)-1);
// Lectura de a pedazos, para archivos que no entran en memoria (el volcado de Discogs).
class FileReader {
 public:
  FileReader() = default;
  ~FileReader() { close(); }
  FileReader(const FileReader&) = delete;
  FileReader& operator=(const FileReader&) = delete;
  bool open(const std::string& path);
  // Bytes leídos; 0 al final, -1 si falla.
  long read(char* buf, size_t n);
  void close();

 private:
  intptr_t h_ = -1;
};
// Escritura de a pedazos, para archivos grandes que se bajan (los modelos de voz a texto). Lo crea de cero.
class FileWriter {
 public:
  FileWriter() = default;
  ~FileWriter() { close(); }
  FileWriter(const FileWriter&) = delete;
  FileWriter& operator=(const FileWriter&) = delete;
  bool open(const std::string& path);
  bool write(const char* data, size_t n);
  void close();

 private:
  intptr_t h_ = -1;
};
// Renombra (y reemplaza `to` si ya existe).
bool rename_file(const std::string& from, const std::string& to);
// Escribe en un temporal y lo renombra encima: si se corta la luz queda el archivo viejo o el nuevo, nunca uno a medias.
bool write_file_atomic(const std::string& path, const std::string& data);
// Agrega al final (lo crea si no existe). Para registros de texto.
bool append_file(const std::string& path, const std::string& data);
bool make_dirs(const std::string& path);
bool remove_file(const std::string& path);
// Borra una carpeta con todo adentro (para los tests). No sigue symlinks.
bool remove_tree(const std::string& path);
std::string temp_dir();

// Carpeta del ejecutable (sin separador final).
std::string exe_dir();
// Dónde van bicho.ini y bicho.db: instalado (hay un "installed" al lado del .exe, Windows), %APPDATA%\bicho;
// si no, al lado del .exe si ahí se puede escribir (modo portable,
// lo normal en XP); si no, %APPDATA%\bicho o ~/.config/bicho.
std::string data_dir();
std::string home_dir();

// Arrancar con el sistema: en Windows, el valor "BiCHO" en HKCU\...\Run; en Linux,
// ~/.config/autostart/bicho.desktop. Apunta a este ejecutable.
bool autostart_enabled();
bool set_autostart(bool on);

// Un dato suelto del bicho fuera de su carpeta: en Windows, en HKCU\Software\ochib, que no dice de quién es (la prueba
// guarda ahí sus fechas, además de en bicho.ini y bicho.db). En Linux no hay: vacío y false.
std::string app_value(const char* name);
bool set_app_value(const char* name, const std::string& value);

// El idioma del sistema, en dos letras ("es", "en"). Vacío si no se sabe.
std::string system_language();

// "Escanear todo el hdd": en Windows, las unidades fijas (C:\, D:\...); en Linux, $HOME y lo
// montado en /mnt y /media.
std::vector<std::string> all_disk_roots();

// Ruta normalizada para comparar y guardar: separadores del sistema, sin separador final
// (salvo la raíz: "C:\" o "/").
std::string clean_path(const std::string& p);
std::string join_path(const std::string& a, const std::string& b);
// Ruta completa, desde la carpeta actual si es relativa (para guardarla y usarla desde otro lado).
std::string absolute_path(const std::string& p);
std::string path_name(const std::string& p);     // último componente
std::string path_parent(const std::string& p);   // "" si no hay
// Las rutas de Windows no distinguen mayúsculas; las de Linux sí.
bool path_equal(const std::string& a, const std::string& b);
// ¿`p` está adentro de `root` (o es la misma)? Si sí, `rel` queda con la parte relativa.
bool path_under(const std::string& p, const std::string& root, std::string* rel = nullptr);

// Argumentos del programa en UTF-8 (en Windows, argv viene en la página de códigos ANSI y pierde caracteres).
std::vector<std::string> utf8_args(int argc, char** argv);
// Para la consola: en Windows, la pone en UTF-8 si se puede.
void console_utf8();

// Si la carpeta está en un disco de la compu (no un CD, una unidad de red o un pendrive): la música
// tiene que estar siempre ahí. En Linux, siempre true.
bool is_local_disk(const std::string& path);
