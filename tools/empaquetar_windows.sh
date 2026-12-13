#!/usr/bin/env bash
# Deja en build/dist una carpeta que funciona con doble clic (Windows, Qt de MSYS2).
# Uso, desde la raíz del repositorio y con /mingw64/bin en el PATH:  bash tools/empaquetar_windows.sh
set -euo pipefail

dist=build/dist
rm -rf "$dist"
mkdir -p "$dist"
cp build/chasqui-gui.exe build/chasqui.exe "$dist/"
windeployqt6 --no-translations "$dist/chasqui-gui.exe" > /dev/null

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

echo "Listo: $dist/chasqui-gui.exe ($(du -sh "$dist" | cut -f1))"

# Las librerías que se redistribuyen exigen incluir sus licencias (Qt es LGPL).
mkdir -p "$dist/licencias"
cp LICENSE "$dist/licencias/chasqui-LICENSE.txt"
paquetes=$(find "$dist" -name '*.dll' -printf '%f\n' | while read -r dll; do
    for origen in "/mingw64/bin/$dll" "/mingw64/share/qt6/plugins/"*/"$dll"; do
        if [ -e "$origen" ]; then pacman -Qoq "$origen"; break; fi
    done
done | sort -u)
{
    echo "Librerías incluidas, obtenidas de MSYS2 (https://packages.msys2.org)."
    echo "Son archivos DLL separados: puede sustituirlos por versiones propias."
    echo "El código fuente de cada una está en la página de su paquete."
    echo
    for p in $paquetes; do
        corto=${p#mingw-w64-x86_64-}
        echo "$(pacman -Q "$p")  -  $(pacman -Qi "$p" | sed -n 's/^Licen[^:]*: *//p')"
        if [ -d "/mingw64/share/licenses/$corto" ]; then
            cp -r "/mingw64/share/licenses/$corto" "$dist/licencias/$corto"
        fi
    done
} > "$dist/licencias/AVISOS.txt"
echo "Licencias de $(echo "$paquetes" | wc -l) paquetes en $dist/licencias"
