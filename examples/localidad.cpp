// Localidad de memoria.
// Uso: localidad filas|columnas|juntos|separados N
//   filas / columnas  : recorren una matriz N x N (localidad espacial)
//   juntos / separados: tocan 3 veces la columna 0 (localidad temporal)
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    if (argc != 3) { std::fputs("uso: localidad filas|columnas|juntos|separados N\n", stderr); return 2; }
    const std::string modo = argv[1];
    const long n = std::atol(argv[2]);
    if (n < 1 || n > 20000) { std::fputs("N debe estar entre 1 y 20000\n", stderr); return 2; }

    std::vector<double> A(static_cast<std::size_t>(n) * static_cast<std::size_t>(n), 1.0);
    auto en = [&](long i, long j) -> double& { return A[static_cast<std::size_t>(i * n + j)]; };

    const auto inicio = std::chrono::steady_clock::now();
    if (modo == "filas") {
        for (long i = 0; i < n; ++i)
            for (long j = 0; j < n; ++j) en(i, j) *= 2.0;
    } else if (modo == "columnas") {
        for (long j = 0; j < n; ++j)
            for (long i = 0; i < n; ++i) en(i, j) *= 2.0;
    } else if (modo == "juntos") {
        for (long i = 0; i < n; ++i) { en(i, 0) += 1; en(i, 0) += 1; en(i, 0) += 1; }
    } else if (modo == "separados") {
        for (int k = 0; k < 3; ++k)
            for (long i = 0; i < n; ++i) en(i, 0) += 1;
    } else {
        std::fputs("modo desconocido\n", stderr);
        return 2;
    }
    const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - inicio).count();

    double suma = 0;   // usar el resultado evita que el compilador elimine los ciclos
    for (double v : A) suma += v;
    std::printf("tiempo_s=%.9f\ncheck=%.0f\n", s, suma);
}
