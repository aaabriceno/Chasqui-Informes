#!/usr/bin/env bash
# Deja en build/dist una carpeta que funciona con doble clic (Windows, Qt de MSYS2).
# Uso, desde la raíz del repositorio y con /mingw64/bin en el PATH:  bash tools/empaquetar_windows.sh
set -euo pipefail

dist=build/dist
rm -rf "$dist"
mkdir -p "$dist"
cp build/informes-gui.exe build/informes.exe "$dist/"
windeployqt6 --no-translations "$dist/informes-gui.exe" > /dev/null

# windeployqt no copia las DLL de terceros de MSYS2: se añaden hasta que no falte ninguna.
while true; do
    nuevas=0
    while read -r dll; do
        if [ ! -e "$dist/$(basename "$dll")" ]; then
            cp "$dll" "$dist/"
            nuevas=1
        fi
    done < <(find "$dist" \( -name '*.exe' -o -name '*.dll' \) -exec ldd {} \; |
             awk '$3 ~ /\/mingw64\/bin\// { print $3 }' | sort -u)
    [ "$nuevas" -eq 0 ] && break
done

echo "Listo: $dist/informes-gui.exe ($(du -sh "$dist" | cut -f1))"
