# Chasqui

*Mide tu código, entrega tu informe.* El nombre viene de los chasquis, los mensajeros incas que corrían por relevos.

Herramienta para los informes de rendimiento de cursos de computación: compila tu programa,
lo ejecuta con distintos tamaños, hilos o variantes, calcula speedup, eficiencia y métricas
propias, y genera un informe A4 en LaTeX con portada, tablas, gráficas, código y hardware.

Tiene interfaz gráfica (Qt) y línea de órdenes. No usa IA ni envía tus datos a ningún servicio.

> Estado: en desarrollo. Probado en Windows 11 con MSYS2. En Ubuntu 24.04 se compilaron la
> línea de órdenes y las pruebas del núcleo y se midió un barrido real; la interfaz gráfica en
> Linux la comprueba la integración continua de GitHub. CUDA (`.cu`) y MPI no se han probado.

## Instalar en Windows

El instalador (`chasqui-<versión>-windows-x64.exe`) no pide permisos de administrador. No está
firmado, así que Windows SmartScreen puede advertirlo: «Más información» → «Ejecutar de todas
formas». Instala el programa, pero **no** el compilador ni LaTeX; para usarlo completo hacen
falta además:

- g++: instala [MSYS2](https://www.msys2.org), ejecuta `pacman -S mingw-w64-x86_64-gcc` y
  añade `C:\msys64\mingw64\bin` a la variable de entorno PATH.
- LaTeX: [MiKTeX](https://miktex.org/download) o TeX Live.

## Requisitos para compilar

- CMake 3.20 o superior y un compilador de C++20.
- Qt 6 (solo para la interfaz gráfica; sin Qt se compila la línea de órdenes).
- El compilador de tus programas (`g++`, `gcc` o `nvcc`).
- XeLaTeX o LuaLaTeX (MiKTeX o TeX Live) para generar el PDF.
- `curl`, solo si quieres descargar logos de universidades.

## Compilar

Windows, en una terminal MSYS2 MINGW64:

```sh
pacman -S mingw-w64-x86_64-gcc mingw-w64-x86_64-cmake mingw-w64-x86_64-make \
          mingw-w64-x86_64-qt6-base mingw-w64-x86_64-qt6-tools
cmake -S . -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build
bash tools/empaquetar_windows.sh      # carpeta build/dist, se abre con doble clic
```

Para generar el instalador, con [Inno Setup 6](https://jrsoftware.org/isinfo.php) y después del
paso anterior: `ISCC.exe tools\instalador.iss` (queda en `build/instalador`).

Linux: instala CMake, g++ y el paquete de desarrollo de Qt 6, y usa los mismos
comandos de `cmake` sin `-G`.

## Uso

Interfaz gráfica: `chasqui-gui` (o `chasqui-gui proyecto.json`). Guía en cuatro pasos: programa,
pruebas, resultados e informe; «Probar con un ejemplo» recorre todos con un programa ya hecho.
En «Pruebas» puedes agregar versiones (CPU y GPU, filas y columnas, secuencial y paralelo...) para
compararlas; el paso 1 recuerda los proyectos recientes y puede abrir una carpeta.
En «Resultados» cada experimento muestra su tabla y su gráfica (speedup, tiempo u otra
métrica contra un parámetro), que se puede guardar como imagen.

Línea de órdenes:

```sh
chasqui hw                                   # CPU, cachés, RAM, GPU
chasqui sweep examples/localidad.json        # ejecuta y guarda los CSV
chasqui report examples/informe_lab2.json    # genera el .tex y el PDF
chasqui logos arequipa                       # busca universidades
chasqui report mi_informe.json --logo uni:UNSA
```

### Proyecto (qué ejecutar)

```json
{
  "nombre": "matmul",
  "fuente": "matmul.cpp",
  "flags": ["-O2", "-fopenmp"],
  "args": ["{n}", "{hilos}"],
  "parametros": { "n": [512, 1024], "hilos": [1, 2, 4, 8] },
  "repeticiones": 5,
  "escala": { "parametro": "hilos", "base": 1 },
  "metricas": { "gflops": "2*n^3/t/1e9" }
}
```

Tu programa puede imprimir `tiempo_s=0.123` para medir solo la parte que interesa; si no lo
hace, se mide el proceso completo. Cualquier otro `clave=valor` que imprima queda como columna.

Para comparar formas de resolver un problema se usan `variantes` y `referencia`, y un archivo
puede tener varios `experimentos`. La referencia completa está en
[proyecto.hpp](core/include/chasqui/proyecto.hpp) y hay un ejemplo en
[localidad.json](examples/localidad.json).

### Informe (qué escribir)

Un informe es una portada y una lista de secciones hechas de bloques: texto, preguntas,
código, hardware, tablas, gráficas, imágenes y salida capturada. Cada curso puede tener su
plantilla, como [paralela.json](examples/plantillas/paralela.json). Los bloques disponibles
están en [informe.hpp](core/include/chasqui/informe.hpp) y hay un ejemplo en
[informe_lab2.json](examples/informe_lab2.json).

## Seguridad

- **Un proyecto ejecuta programas.** Abre solo proyectos de confianza. La interfaz muestra
  qué va a ejecutar y pide confirmación; `chasqui sweep` lo ejecuta directamente.
- No necesita administrador ni root, y los programas se lanzan sin shell y con tiempo límite.
- El texto se escapa, LaTeX se compila con `-no-shell-escape` y los archivos que cita un
  informe deben estar en su carpeta (salvo el logo).

## Logos

El repositorio no incluye logos: son marcas de cada universidad. Solo guarda la dirección de
cada uno ([logos.cpp](core/src/logos.cpp)) y descarga el que pidas. Úsalos únicamente como lo
permita tu universidad.

## Contribuir

Se aceptan pull requests. Antes de enviar uno, compila sin avisos y ejecuta `ctest`.

- Lo específico de un curso va en una plantilla, no en el código.
- Para agregar una universidad, añade una línea al catálogo de
  [logos.cpp](core/src/logos.cpp) con una dirección HTTPS a un PNG o JPG.
- No subas enunciados, material de docentes ni datos personales.

## Licencia

[MIT](LICENSE). Incluye [nlohmann/json](third_party/nlohmann/README.md), también con licencia MIT.
