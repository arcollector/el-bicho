# DLLs de Windows XP SP3

Para que `check_xp_imports.sh` compare contra lo que XP tiene de verdad (y no solo contra la lista negra):

1. En la VM con XP SP3, copiá estos archivos de `C:\WINDOWS\system32\` a esta carpeta:
   `kernel32.dll`, `user32.dll`, `gdi32.dll`, `advapi32.dll`, `ws2_32.dll`, `msvcrt.dll`, `shell32.dll`
2. Corré `./build.sh xp-exports`. Genera `tools/xp_exports/<dll>.txt` con las funciones que exporta cada una.
3. Desde ahí, cada `./build.sh xp` falla si el `.exe` usa una función que no está en esas listas.

Las DLLs no se reparten con el programa: son solo para este control.
