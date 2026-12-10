# Imagen de compilación del bicho: XP (MinGW-w64 i686, msvcrt) + Linux (g++ nativo, X11).
FROM debian:bookworm

RUN apt-get update && apt-get install -y --no-install-recommends \
      build-essential cmake ninja-build pkg-config file git \
      g++-mingw-w64-i686 mingw-w64-tools binutils-mingw-w64-i686 \
      libx11-dev \
      python3 python3-fonttools python3-pil \
      xvfb x11-apps imagemagick xdotool xclip \
    && rm -rf /var/lib/apt/lists/*

# Modelo de hilos "win32" de MinGW (el default de Debian): no arrastra winpthreads.
# El bicho no usa std::thread; los hilos van por la capa os/ (CreateThread).

WORKDIR /src
