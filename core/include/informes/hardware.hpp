#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace informes {

struct Cache {
    int nivel = 0;              // 1, 2, 3...
    std::string tipo;           // "datos", "instrucciones" o "unificada"
    std::uint64_t bytes = 0;    // tamaño de cada una
    unsigned cantidad = 0;      // cuántas iguales hay en el equipo
};

// "8 × 32 KiB", "16 MiB"
std::string describir_cache(const Cache& cache);

struct HardwareInfo {
    std::string os;
    std::string cpu_model;
    unsigned logical_cores = 0;
    unsigned physical_cores = 0;    // 0 = no se pudo saber
    std::vector<Cache> caches;      // ordenadas por nivel
    std::uint64_t ram_bytes = 0;
    std::vector<std::string> gpus;  // "NVIDIA ..., 8192 MiB, driver ..."
};

// Solo lecturas pasivas (registro, /proc, nvidia-smi): no requiere privilegios.
HardwareInfo detect_hardware();

} // namespace informes
