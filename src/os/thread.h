#pragma once
// Hilos y mutex mínimos. En XP no hay std::thread con MinGW (modelo win32) ni SRWLOCK:
// se usan CreateThread y CRITICAL_SECTION. En Linux, pthreads.
#include <functional>

class Mutex {
 public:
  Mutex();
  ~Mutex();
  Mutex(const Mutex&) = delete;
  Mutex& operator=(const Mutex&) = delete;
  void lock();
  void unlock();

 private:
  alignas(8) unsigned char storage_[64];
};

class Lock {
 public:
  explicit Lock(Mutex& m) : m_(m) { m_.lock(); }
  ~Lock() { m_.unlock(); }
  Lock(const Lock&) = delete;
  Lock& operator=(const Lock&) = delete;

 private:
  Mutex& m_;
};

class Thread {
 public:
  Thread() = default;
  ~Thread();  // espera a que termine
  Thread(const Thread&) = delete;
  Thread& operator=(const Thread&) = delete;
  bool start(std::function<void()> fn);
  void join();
  bool running() const { return handle_ != nullptr; }

 private:
  std::function<void()> fn_;
  void* handle_ = nullptr;
  static void entry(Thread* t) { t->fn_(); }
  friend struct ThreadEntry;
};

void sleep_ms(int ms);
