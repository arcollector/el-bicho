// getaddrinfo and freeaddrinfo for mbedTLS (net_sockets.c), which calls them to connect. They are in ws2_32.dll
// from XP on; 98 lacks them. As in gui/src/win9x_shims.cpp, the import pointer is ours: on XP and later it calls
// the real functions; on 98 it resolves with gethostbyname (IPv4 only, which is all 98 has).
//
// Compiled into the .exe files that connect (see CMakeLists.txt), not into a library: a library object would only
// be linked if something asked for it, and nothing asks for an import pointer by name.
#include <winsock2.h>
#include <ws2tcpip.h>

#include <cstdlib>
#include <cstring>

namespace {

// No function-local "static": see gui/src/win9x_shims.cpp. GetProcAddress every time costs nothing.
FARPROC real(const char* name) {
  HMODULE ws = GetModuleHandleA("ws2_32.dll");
  return ws ? GetProcAddress(ws, name) : nullptr;
}

// One block per result: the addrinfo followed by its sockaddr_in, freed with a single free().
struct Entry {
  addrinfo ai;
  sockaddr_in sa;
};

int WSAAPI shim_getaddrinfo(const char* node, const char* service, const addrinfo* hints, addrinfo** res) {
  typedef int(WSAAPI * Fn)(const char*, const char*, const addrinfo*, addrinfo**);
  const Fn f = (Fn)(void*)real("getaddrinfo");
  if (f) return f(node, service, hints, res);

  *res = nullptr;
  if (hints && hints->ai_family != AF_UNSPEC && hints->ai_family != AF_INET) return EAI_FAMILY;
  u_short port = 0;
  if (service && *service) {
    char* end = nullptr;
    const long p = std::strtol(service, &end, 10);
    if (*end || p < 0 || p > 65535) return EAI_SERVICE;
    port = htons((u_short)p);
  }

  // The addresses, in network order: a literal one, or the name's.
  u_long addrs[16];
  int n = 0;
  if (!node) {
    addrs[n++] = htonl((hints && (hints->ai_flags & AI_PASSIVE)) ? INADDR_ANY : INADDR_LOOPBACK);
  } else {
    const u_long lit = inet_addr(node);
    if (lit != INADDR_NONE || !std::strcmp(node, "255.255.255.255")) {
      addrs[n++] = lit;
    } else {
      const hostent* h = gethostbyname(node);
      if (!h || h->h_addrtype != AF_INET || h->h_length != 4) return EAI_NONAME;
      for (int i = 0; h->h_addr_list[i] && n < 16; ++i) std::memcpy(&addrs[n++], h->h_addr_list[i], 4);
      if (!n) return EAI_NONAME;
    }
  }

  addrinfo* first = nullptr;
  addrinfo** tail = &first;
  for (int i = 0; i < n; ++i) {
    Entry* e = (Entry*)std::calloc(1, sizeof(Entry));
    if (!e) {
      while (first) {
        addrinfo* next = first->ai_next;
        std::free(first);
        first = next;
      }
      return EAI_MEMORY;
    }
    e->sa.sin_family = AF_INET;
    e->sa.sin_port = port;
    e->sa.sin_addr.s_addr = addrs[i];
    e->ai.ai_family = AF_INET;
    e->ai.ai_socktype = hints ? hints->ai_socktype : 0;
    e->ai.ai_protocol = hints ? hints->ai_protocol : 0;
    e->ai.ai_addrlen = sizeof(sockaddr_in);
    e->ai.ai_addr = (sockaddr*)&e->sa;
    *tail = &e->ai;
    tail = &e->ai.ai_next;
  }
  *res = first;
  return 0;
}

void WSAAPI shim_freeaddrinfo(addrinfo* ai) {
  typedef void(WSAAPI * Fn)(addrinfo*);
  const Fn f = (Fn)(void*)real("freeaddrinfo");
  if (f) return f(ai);
  while (ai) {  // ai is the first member of its Entry: freeing it frees the whole block
    addrinfo* next = ai->ai_next;
    std::free(ai);
    ai = next;
  }
}

}  // namespace

extern "C" {
__attribute__((used)) void* shim_imp_getaddrinfo __asm__("__imp__getaddrinfo@16") = (void*)&shim_getaddrinfo;
__attribute__((used)) void* shim_imp_freeaddrinfo __asm__("__imp__freeaddrinfo@4") = (void*)&shim_freeaddrinfo;
}
