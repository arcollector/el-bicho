#!/bin/sh
# Revisa que los binarios de Linux anden con glibc 2.17: ningún símbolo más nuevo, y que solo
# pidan bibliotecas que trae cualquier Linux (más libsqlite3.so y libgui.so, que van al lado). libX11 no:
# la carga libgui.so al abrir la ventana.
# uso: sh tools/check_glibc.sh out/linux64/bicho out/linux64/bicho-cli out/linux64/libsqlite3.so out/linux64/libgui.so
MAX=2.17
fail=0
for f in "$@"; do
  v=$(objdump -T "$f" | grep -o 'GLIBC_[0-9.]*' | sed 's/GLIBC_//' | sort -t. -k1,1n -k2,2n -k3,3n -u | tail -1)
  newer=$(printf '%s\n%s\n' "$v" "$MAX" | sort -t. -k1,1n -k2,2n -k3,3n | tail -1)
  if [ "$newer" != "$MAX" ]; then echo "FALLA $f pide glibc $v (máximo $MAX)"; fail=1; fi
  for n in $(readelf -d "$f" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p'); do
    case "$n" in
      libc.so.6|libm.so.6|libpthread.so.0|libdl.so.2|librt.so.1|ld-linux*.so.2|libsqlite3.so|libgui.so) ;;
      *) echo "FALLA $f pide $n"; fail=1 ;;
    esac
  done
  [ $fail = 0 ] && echo "ok    $(basename "$f"): glibc $v, $(readelf -d "$f" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p' | tr '\n' ' ')"
done
exit $fail
