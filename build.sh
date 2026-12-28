#!/bin/sh
# ./build.sh [xp|dist-xp|dist-win|linux|linux32|linux64|dist-linux|voice|all|assets|xp-exports|eval|shell]   (por defecto: all)
# Compila el monorepo (gui/ y bicho/) dentro del contenedor de Docker. Los binarios quedan en out/xp y out/linux (desarrollo);
# dist-linux deja los de entregar en out/linux32, out/linux64 y out/dist/bicho-linux{32,64}.tar.gz;
# dist-xp, out/dist/bicho-xp.zip (sin el ini, el db ni los modelos de voz de out/xp, que son tuyos);
# dist-win, out/dist/bicho-setup.exe: el instalador de Windows (XP y los nuevos), con lo mismo.
# dist-ff, out/dist/bicho-ff-setup.exe y bicho-ff-linux{32,64}.tar.gz: la versión "friends & family" para regalar (sin serial, con marca de agua,
# deja de andar a los FF_DAYS días de armada; por defecto 15). Anda en XP y en los Windows nuevos.
set -e
cd "$(dirname "$0")"
TARGET="${1:-all}"

docker build -q -t bicho-build docker/ >/dev/null

# En Git Bash de Windows, evitar que MSYS reescriba las rutas que se pasan a docker.
export MSYS_NO_PATHCONV=1

run() {
  docker run --rm -v "$(pwd)":/src -w /src bicho-build sh -c "$1"
}

XP='cmake -S . -B out/xp -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-i686-xp.cmake -DCMAKE_BUILD_TYPE=Release &&
    cmake --build out/xp &&
    sh bicho/tools/check_imports.sh xp out/xp/bicho.exe out/xp/bicho-cli.exe out/xp/gui.dll out/xp/sqlite3.dll &&
    sh bicho/tools/check_imports.sh 98 out/xp/bicho.exe out/xp/bicho-cli.exe out/xp/gui.dll out/xp/sqlite3.dll'
LINUX='cmake -S . -B out/linux -G Ninja -DCMAKE_BUILD_TYPE=Release &&
    cmake --build out/linux'
# Voz a texto: bicho-whisper (whisper.cpp) en dos variantes, AVX2 y SSE 4.2; el bicho corre la que puede.
# En Windows es de 64 bits (el bicho.exe de XP es de 32) y queda al lado de bicho.exe.
voice() {  # $1 = nombre, $2 = opciones de cmake, $3 = carpeta del bicho
  echo "for v in avx2 sse; do
      cmake -S bicho/voice -B out/voice-$1-\$v -G Ninja -DCMAKE_BUILD_TYPE=Release -DBICHO_CPU=\$v $2 >/dev/null &&
      cmake --build out/voice-$1-\$v && mkdir -p $3 && cp out/voice-$1-\$v/bicho-whisper* $3/ || exit 1; done"
}
VOICE_WIN=$(voice win64 -DCMAKE_TOOLCHAIN_FILE=/src/cmake/mingw-x86_64.cmake out/xp)
VOICE_LINUX=$(voice linux "" out/linux)

# Linux para entregar, en 32 y 64 bits: CentOS 7 (glibc 2.17) con GCC 10, la imagen manylinux2014
# (ya trae libX11-devel). Anda en cualquier Linux con glibc 2.17 o más nueva.
linux_old() {  # $1 = x86_64 | i686, $2 = 64 | 32, $3 = cuándo vence (friends & family; vacío: la normal)
  D=out/linux$2 N=bicho-linux$2
  [ -n "${3:-}" ] && D=out/linux-ff$2 N=bicho-ff-linux$2
  docker run --rm -v "$(pwd)":/src -w /src quay.io/pypa/manylinux2014_$1 sh -c "
    cmake -S . -B $D -DCMAKE_BUILD_TYPE=Release -DBICHO_FF_UNTIL=${3:-} -Wno-deprecated >/dev/null &&
    cmake --build $D -j8 &&
    for v in avx2 sse; do cmake -S bicho/voice -B out/voice-linux$2-\$v -DCMAKE_BUILD_TYPE=Release -DBICHO_CPU=\$v >/dev/null &&
      cmake --build out/voice-linux$2-\$v -j8 && cp out/voice-linux$2-\$v/bicho-whisper* $D/ || exit 1; done &&
    sh bicho/tools/check_glibc.sh $D/bicho $D/bicho-cli $D/bicho-whisper $D/bicho-whisper-sse $D/libsqlite3.so $D/libgui.so &&
    { $D/bicho-cli selftest > /tmp/st.txt; r=\$?; tail -1 /tmp/st.txt; [ \$r = 0 ]; } &&
    rm -rf /tmp/p && mkdir -p /tmp/p/bicho out/dist &&
    cp -r $D/bicho $D/bicho-whisper $D/bicho-whisper-sse $D/libsqlite3.so $D/libgui.so $D/lang /tmp/p/bicho/ &&
    tar -C /tmp/p -czf out/dist/$N.tar.gz bicho && echo out/dist/$N.tar.gz"
}

case "$TARGET" in
  xp)     run "$XP" ;;
  dist-xp)
    run "$XP && rm -rf /tmp/p && mkdir -p /tmp/p/bicho out/dist &&
      cp out/xp/bicho.exe out/xp/gui.dll out/xp/sqlite3.dll out/xp/bicho-whisper.exe out/xp/bicho-whisper-sse.exe bicho/LICENCIAS.txt /tmp/p/bicho/ &&
      cp -r out/xp/lang /tmp/p/bicho/ && rm -f out/dist/bicho-windows.zip && cd /tmp/p && python3 -m zipfile -c /src/out/dist/bicho-windows.zip bicho && echo out/dist/bicho-windows.zip" ;;
  dist-win)
    # El instalador de Windows (NSIS): los mismos archivos que dist-xp, con accesos directos y desinstalador.
    run "$XP && rm -rf /tmp/p && mkdir -p /tmp/p/win/lang out/dist &&
      cp out/xp/bicho.exe out/xp/gui.dll out/xp/sqlite3.dll out/xp/bicho-whisper.exe out/xp/bicho-whisper-sse.exe bicho/LICENCIAS.txt /tmp/p/win/ &&
      cp out/xp/lang/*.json /tmp/p/win/lang/ &&
      N=\$(sed -n 's/#define BICHO_BUILD //p' out/xp/_bicho/version_rc.h) &&
      makensis -V2 -INPUTCHARSET UTF8 -DSRC=/tmp/p/win -DBUILD=\$N -DICON=/src/bicho/assets/gen/bicho.ico -DOUT=/src/out/dist/bicho-setup.exe bicho/tools/installer.nsi &&
      echo out/dist/bicho-setup.exe" ;;
  dist-ff)
    UNTIL=$(( $(date +%s) + ${FF_DAYS:-15} * 86400 ))
    run "cmake -S . -B out/xp-ff -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-i686-xp.cmake -DCMAKE_BUILD_TYPE=Release -DBICHO_FF_UNTIL=$UNTIL >/dev/null &&
      cmake --build out/xp-ff --target bicho &&
      sh bicho/tools/check_imports.sh xp out/xp-ff/bicho.exe out/xp-ff/gui.dll out/xp-ff/sqlite3.dll &&
      sh bicho/tools/check_imports.sh 98 out/xp-ff/bicho.exe out/xp-ff/gui.dll out/xp-ff/sqlite3.dll &&
      rm -rf /tmp/p && mkdir -p /tmp/p/win/lang out/dist && rm -f out/dist/bicho-ff.zip &&
      cp out/xp-ff/bicho.exe out/xp-ff/gui.dll out/xp-ff/sqlite3.dll out/xp/bicho-whisper.exe out/xp/bicho-whisper-sse.exe bicho/LICENCIAS.txt /tmp/p/win/ &&
      cp out/xp-ff/lang/*.json /tmp/p/win/lang/ &&
      N=\$(sed -n 's/#define BICHO_BUILD //p' out/xp-ff/_bicho/version_rc.h) &&
      makensis -V2 -INPUTCHARSET UTF8 -DSRC=/tmp/p/win -DBUILD=\$N -DICON=/src/bicho/assets/gen/bicho.ico -DOUT=/src/out/dist/bicho-ff-setup.exe bicho/tools/installer.nsi &&
      echo \"out/dist/bicho-ff-setup.exe: vence el \$(date -d @$UNTIL +%Y-%m-%d)\""
    linux_old x86_64 64 $UNTIL && linux_old i686 32 $UNTIL ;;
  linux)  run "$LINUX" ;;
  # El server de la web (bicho/src/web): out/linux/bicho-web. Va en el VPS, no en los paquetes.
  web)    run "cmake -S . -B out/linux -G Ninja -DCMAKE_BUILD_TYPE=Release >/dev/null && cmake --build out/linux --target bicho-web" ;;
  # La página (web/site) y el panel (web/admin), en Svelte: todo web/public/ (la página primero, que lo vacía;
  # el panel después, en web/public/admin/). Node solo para compilar, en su contenedor.
  front|admin) docker run --rm -v "$(pwd)/web":/web -w /web node:22-alpine sh -c "cd site && npm install --no-audit --no-fund --loglevel=error && npm run build && cd ../admin && npm install --no-audit --no-fund --loglevel=error && npm run build" ;;
  linux64) linux_old x86_64 64 ;;
  linux32) linux_old i686 32 ;;
  dist-linux) linux_old x86_64 64 && linux_old i686 32 ;;
  voice)  run "$VOICE_WIN && $VOICE_LINUX" ;;
  all)    run "$XP && $LINUX && $VOICE_WIN && $VOICE_LINUX" ;;
  assets) run "python3 bicho/tools/prep_assets.py" ;;
  xp-exports)
    # Listas de funciones que exportan las DLLs de XP (ver bicho/tools/xp_dlls/README.md).
    run 'mkdir -p bicho/tools/exports/xp && for f in bicho/tools/xp_dlls/*.dll bicho/tools/xp_dlls/*.DLL; do
           [ -f "$f" ] || continue
           n=$(basename "$f" | tr A-Z a-z); n=${n%.dll}
           i686-w64-mingw32-objdump -p "$f" | awk "/\[Ordinal\/Name Pointer\] Table/{t=1;next} t && /^\t\[/{print \$NF} t && /^$/{t=0}" | sort -u > bicho/tools/exports/xp/$n.txt
           echo "$n: $(wc -l < bicho/tools/exports/xp/$n.txt) funciones"
         done' ;;
  # El catálogo de los widgets (gui/demo): out/xp/gui-demo.exe y out/linux/gui-demo. No va en los paquetes.
  demo)   run "cmake -S . -B out/xp -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-i686-xp.cmake -DCMAKE_BUILD_TYPE=Release >/dev/null &&
      cmake --build out/xp --target gui-demo && sh bicho/tools/check_imports.sh xp out/xp/gui-demo.exe &&
      cmake -S . -B out/linux -G Ninja -DCMAKE_BUILD_TYPE=Release >/dev/null && cmake --build out/linux --target gui-demo" ;;
  test-x11) run "LANG=C.UTF-8 BICHO_TEST_LLM=${BICHO_TEST_LLM:-0} sh bicho/tools/test_x11.sh" ;;
  # Corre en el host, no en Docker: maneja la VM de VirtualBox con XP (ver tools/test_xp.ps1).
  test-xp) powershell.exe -NoProfile -ExecutionPolicy Bypass -File bicho/tools/test_xp.ps1 ;;
  test)   run "out/linux/bicho-cli selftest && out/linux/bicho-cli bench" ;;
  eval)   run "sh bicho/tools/eval_web.sh ${2:-}" ;;  # la prueba del bicho web (gasta LLM: unos US$ 0,25)
  shell)  docker run --rm -it -v "$(pwd)":/src -w /src bicho-build bash ;;
  *) echo "uso: $0 [xp|dist-xp|dist-ff|linux|linux32|linux64|dist-linux|voice|all|test|test-x11|test-xp|demo|assets|xp-exports|shell]"; exit 1 ;;
esac
