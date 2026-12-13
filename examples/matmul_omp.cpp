// Ejemplo: multiplicación de matrices con OpenMP.
// Uso: matmul_omp [n] [hilos]
// Imprime sus resultados como clave=valor para que `informes` los capture.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <omp.h>

int main(int argc, char** argv) {
    const int n = argc > 1 ? std::atoi(argv[1]) : 512;
    const int threads = argc > 2 ? std::atoi(argv[2]) : omp_get_max_threads();
    if (n < 1 || n > 8192 || threads < 1) { std::fputs("argumentos inválidos\n", stderr); return 1; }
    omp_set_num_threads(threads);

    std::vector<double> A(static_cast<size_t>(n) * n, 1.0), B(A), C(A.size(), 0.0);
    const auto t0 = std::chrono::steady_clock::now();
#pragma omp parallel for
    for (int i = 0; i < n; ++i)
        for (int k = 0; k < n; ++k) {
            const double a = A[static_cast<size_t>(i) * n + k];
            for (int j = 0; j < n; ++j) C[static_cast<size_t>(i) * n + j] += a * B[static_cast<size_t>(k) * n + j];
        }
    const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();

    std::printf("n=%d\nhilos=%d\ntiempo_s=%.6f\ncheck=%.1f\n", n, threads, s, C[0]);
    return 0;
}
