# informes

Herramienta para los informes de rendimiento de cursos de computación: compila tu programa,
lo ejecuta con distintos tamaños, hilos o variantes, calcula speedup, eficiencia y métricas
propias, y genera un informe A4 en LaTeX con portada, tablas, gráficas, código y hardware.

Tiene interfaz gráfica (Qt) y línea de órdenes. No usa IA ni envía tus datos a ningún servicio.

> Estado: en desarrollo. Probado en Windows 11 con MSYS2. **El código para Linux está escrito
> pero todavía no se ha compilado ni probado**; CUDA (`.cu`) tampoco se ha probado en una GPU.

## Requisitos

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

Linux (sin probar): instala CMake, g++ y el paquete de desarrollo de Qt 6, y usa los mismos
comandos de `cmake` sin `-G`.

## Uso

Interfaz gráfica: `informes-gui` (o `informes-gui proyecto.json`).

Línea de órdenes:

```sh
informes hw                                   # CPU, cachés, RAM, GPU
informes sweep examples/localidad.json        # ejecuta y guarda los CSV
informes report examples/informe_lab2.json    # genera el .tex y el PDF
informes logos arequipa                       # busca universidades
informes report mi_informe.json --logo uni:UNSA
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
[proyecto.hpp](core/include/informes/proyecto.hpp) y hay un ejemplo en
[localidad.json](examples/localidad.json).

### Informe (qué escribir)

Un informe es una portada y una lista de secciones hechas de bloques: texto, preguntas,
código, hardware, tablas, gráficas, imágenes y salida capturada. Cada curso puede tener su
plantilla, como [paralela.json](examples/plantillas/paralela.json). Los bloques disponibles
están en [informe.hpp](core/include/informes/informe.hpp) y hay un ejemplo en
[informe_lab2.json](examples/informe_lab2.json).

## Seguridad

- **Un proyecto ejecuta programas.** Abre solo proyectos de confianza. La interfaz muestra
  qué va a ejecutar y pide confirmación; `informes sweep` lo ejecuta directamente.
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
