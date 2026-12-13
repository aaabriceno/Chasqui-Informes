#include "informes/hardware.hpp"

#include "informes/process.hpp"

#include <charconv>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <tuple>
#include <sstream>
#include <thread>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace informes {

namespace {

std::string trim(std::string s) {
    const char* ws = " \t\r\n";
    auto b = s.find_first_not_of(ws);
    if (b == std::string::npos) return {};
    auto e = s.find_last_not_of(ws);
    return s.substr(b, e - b + 1);
}

std::vector<std::string> detect_nvidia_gpus() {
    RunOptions o;
    o.argv = {"nvidia-smi", "--query-gpu=name,memory.total,driver_version", "--format=csv,noheader"};
    o.timeout = std::chrono::milliseconds(5000);
    o.max_output = 16 * 1024;
    RunResult r = run_process(o);
    std::vector<std::string> gpus;
    if (!r.started || r.exit_code != 0) return gpus;
    std::istringstream in(r.output);
    for (std::string line; std::getline(in, line);) {
        line = trim(line);
        if (!line.empty()) gpus.push_back(line);
    }
    return gpus;
}

#ifdef _WIN32
std::string reg_string(const char* subkey, const char* value) {
    char buf[512];
    DWORD size = sizeof(buf);
    if (RegGetValueA(HKEY_LOCAL_MACHINE, subkey, value, RRF_RT_REG_SZ, nullptr, buf, &size) != ERROR_SUCCESS)
        return {};
    return trim(buf);
}
#endif

// (nivel, tipo, bytes) -> cantidad
using ContadorCaches = std::map<std::tuple<int, std::string, std::uint64_t>, unsigned>;

#ifdef _WIN32
void detectar_nucleos_y_caches(HardwareInfo& hw, ContadorCaches& caches) {
    DWORD bytes = 0;
    GetLogicalProcessorInformation(nullptr, &bytes);
    std::vector<SYSTEM_LOGICAL_PROCESSOR_INFORMATION> info(bytes / sizeof(SYSTEM_LOGICAL_PROCESSOR_INFORMATION));
    if (info.empty() || !GetLogicalProcessorInformation(info.data(), &bytes)) return;
    for (const auto& e : info) {
        if (e.Relationship == RelationProcessorCore) ++hw.physical_cores;
        if (e.Relationship != RelationCache) continue;
        const char* tipo = e.Cache.Type == CacheData ? "datos"
                           : e.Cache.Type == CacheInstruction ? "instrucciones"
                           : e.Cache.Type == CacheUnified ? "unificada" : nullptr;
        if (tipo) ++caches[{e.Cache.Level, tipo, e.Cache.Size}];
    }
}
#else
std::string primera_linea(const std::filesystem::path& p) {
    std::ifstream f(p);
    std::string s;
    std::getline(f, s);
    return trim(s);
}

void detectar_nucleos_y_caches(HardwareInfo& hw, ContadorCaches& caches) {
    std::set<std::string> nucleos, vistas;
    for (unsigned cpu = 0; cpu < 4096; ++cpu) {
        const std::filesystem::path base = "/sys/devices/system/cpu/cpu" + std::to_string(cpu);
        std::error_code ec;
        if (!std::filesystem::exists(base, ec)) break;
        const std::string hermanos = primera_linea(base / "topology/thread_siblings_list");
        if (!hermanos.empty()) nucleos.insert(hermanos);
        for (unsigned i = 0; i < 16; ++i) {
            const auto idx = base / "cache" / ("index" + std::to_string(i));
            const std::string tam = primera_linea(idx / "size");   // p. ej. "32K"
            if (tam.empty()) break;
            const int nivel = std::atoi(primera_linea(idx / "level").c_str());
            const std::string t = primera_linea(idx / "type");
            const std::string tipo = t == "Data" ? "datos" : t == "Instruction" ? "instrucciones" : "unificada";
            // Cada caché compartida aparece en varias CPU: se cuenta una sola vez.
            if (!vistas.insert(std::to_string(nivel) + tipo + primera_linea(idx / "shared_cpu_list")).second) continue;
            std::uint64_t n = std::strtoull(tam.c_str(), nullptr, 10);
            if (tam.back() == 'K') n *= 1024;
            if (tam.back() == 'M') n *= 1024 * 1024;
            ++caches[{nivel, tipo, n}];
        }
    }
    hw.physical_cores = static_cast<unsigned>(nucleos.size());
}
#endif

} // namespace

std::string describir_cache(const Cache& c) {
    const bool mib = c.bytes >= 1024 * 1024;
    const double valor = static_cast<double>(c.bytes) / (mib ? 1024.0 * 1024 : 1024.0);
    char buf[32];
    auto r = std::to_chars(buf, buf + sizeof buf, valor);
    const std::string tam = std::string(buf, r.ptr) + (mib ? " MiB" : " KiB");
    return c.cantidad > 1 ? std::to_string(c.cantidad) + " × " + tam : tam;
}

HardwareInfo detect_hardware() {
    HardwareInfo hw;
    hw.logical_cores = std::thread::hardware_concurrency();

#ifdef _WIN32
    hw.cpu_model = reg_string("HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", "ProcessorNameString");
    const char* ver = "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
    std::string name = reg_string(ver, "ProductName");
    std::string display = reg_string(ver, "DisplayVersion");
    std::string build = reg_string(ver, "CurrentBuildNumber");
    // El registro deja "Windows 10" en Windows 11; el número de compilación (>= 22000) lo delata.
    if (std::atoi(build.c_str()) >= 22000 && name.rfind("Windows 10", 0) == 0)
        name.replace(0, 10, "Windows 11");
    hw.os = name;
    if (!display.empty()) hw.os += " " + display;
    if (!build.empty()) hw.os += " (build " + build + ")";
    MEMORYSTATUSEX ms{};
    ms.dwLength = sizeof(ms);
    if (GlobalMemoryStatusEx(&ms)) hw.ram_bytes = ms.ullTotalPhys;
#else
    {
        std::ifstream f("/proc/cpuinfo");
        for (std::string line; std::getline(f, line);) {
            if (line.rfind("model name", 0) == 0) {
                auto c = line.find(':');
                if (c != std::string::npos) hw.cpu_model = trim(line.substr(c + 1));
                break;
            }
        }
    }
    {
        std::ifstream f("/proc/meminfo");
        for (std::string line; std::getline(f, line);) {
            if (line.rfind("MemTotal:", 0) == 0) {
                hw.ram_bytes = std::strtoull(line.c_str() + 9, nullptr, 10) * 1024ull;
                break;
            }
        }
    }
    {
        std::ifstream f("/etc/os-release");
        for (std::string line; std::getline(f, line);) {
            if (line.rfind("PRETTY_NAME=", 0) == 0) {
                std::string v = line.substr(12);
                if (v.size() >= 2 && v.front() == '"' && v.back() == '"') v = v.substr(1, v.size() - 2);
                hw.os = v;
                break;
            }
        }
    }
#endif

    ContadorCaches caches;
    detectar_nucleos_y_caches(hw, caches);
    for (const auto& [clave, cantidad] : caches)
        hw.caches.push_back({std::get<0>(clave), std::get<1>(clave), std::get<2>(clave), cantidad});

    hw.gpus = detect_nvidia_gpus();
    return hw;
}

} // namespace informes
