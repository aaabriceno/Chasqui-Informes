#pragma once
// Hito 4 y 5: ejecutar un barrido completo y calcular speedup, eficiencia y métricas propias.
//
// Decisión sobre el tiempo: si el programa imprime `<clave_tiempo>=<segundos>` en TODAS las
// repeticiones de un punto, se usa ese valor (mide solo el cómputo). Si no, se usa el tiempo
// de pared del proceso (incluye el arranque). Cada fila indica cuál se usó.

#include "informes/parametros.hpp"
#include "informes/stats.hpp"
#include "informes/units.hpp"

#include <atomic>
#include <chrono>
#include <filesystem>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace informes {

// Una variante es otra forma de resolver el mismo problema: secuencial / OpenMP, filas /
// columnas, CPU / GPU. Lo que se deja vacío se hereda del experimento.
struct Variante {
    std::string nombre;
    std::filesystem::path fuente;           // si fuente o programa no están vacíos, sustituyen a ambos
    std::string programa;
    std::string compilador;
    std::optional<std::vector<std::string>> flags;
    std::optional<std::vector<std::string>> args;
    std::vector<std::string> omite;         // parámetros que no usa (no se repite por ellos)
};

constexpr std::size_t kMaxVariantes = 32;

struct ConfigBarrido {
    std::string nombre = "barrido";

    // Exactamente uno de los dos: `fuente` (se compila) o `programa` (ya compilado).
    std::filesystem::path fuente;
    std::string programa;
    std::string compilador;                 // vacío = automático
    std::vector<std::string> flags;         // vacío = flags por defecto

    std::vector<std::string> args;          // plantillas con {parametro}
    std::filesystem::path directorio_trabajo;
    std::vector<Parametro> parametros;

    int repeticiones = 5;                   // 1..100000
    int calentamiento = 0;                  // ejecuciones descartadas antes de medir (0..100)
    std::chrono::seconds timeout{60};       // por ejecución
    std::string clave_tiempo = "tiempo_s";  // segundos, impreso por el programa
    TimeUnit unidad = TimeUnit::Milliseconds;  // unidad de las columnas de tiempo en el CSV

    std::vector<Variante> variantes;        // vacío = una sola forma de ejecutar

    // Speedup = t_base / t. El punto base es:
    //   - con `referencia`: esa variante, con los mismos parámetros (y param_escala = valor_base);
    //   - sin `referencia`: la misma variante con param_escala = valor_base.
    // Eficiencia = speedup / valor de param_escala (solo si hay param_escala).
    std::string referencia;                 // nombre de una variante; vacío = ninguna
    std::string param_escala;               // vacío = sin speedup/eficiencia
    double valor_base = 1;

    // Métricas propias, en orden; pueden usar las anteriores.
    std::vector<std::pair<std::string, std::string>> metricas;
};

// Lanza std::invalid_argument con un mensaje claro si la configuración no es válida.
void validar(const ConfigBarrido& config);

struct Fila {
    std::string variante;                   // vacío si no hay variantes
    Punto punto;
    std::string error;                      // vacío = correcto
    bool tiempo_del_programa = false;       // true: viene de clave_tiempo; false: tiempo de pared
    Summary tiempo;                         // en segundos
    std::map<std::string, Summary> claves;  // lo demás que imprimió el programa
    double t_base = std::numeric_limits<double>::quiet_NaN();                    // tiempo base (segundos) para este punto
    double speedup = std::numeric_limits<double>::quiet_NaN();
    double eficiencia = std::numeric_limits<double>::quiet_NaN();
    std::vector<std::pair<std::string, double>> metricas;  // métricas propias, mismo orden que config
};

// Una ejecución prevista: qué variante (índice; 0 si no hay variantes) con qué valores.
struct Ejecucion {
    std::size_t variante = 0;
    Punto punto;
};

// Todas las ejecuciones, en orden: la variante varía más lento que los parámetros.
std::vector<Ejecucion> planificar(const ConfigBarrido& config);

// La configuración con los cambios de la variante aplicados.
ConfigBarrido config_de_variante(const ConfigBarrido& config, std::size_t variante);

// Ejecuta un punto (repeticiones + calentamiento). `binario` se usa si hay `fuente`.
// Un fallo de ejecución no lanza: queda en Fila::error.
Fila ejecutar_punto(const ConfigBarrido& config, const std::filesystem::path& binario, const Punto& punto);

// Rellena t_base, speedup, eficiencia y métricas propias. Devuelve advertencias
// (por ejemplo: "no hay baseline para ...", "la métrica 'x' usa una variable inexistente").
std::vector<std::string> calcular_metricas(const ConfigBarrido& config, std::vector<Fila>& filas);

struct Compilacion {
    std::string variante;                   // vacío si no hay variantes
    std::string compilador;
    std::vector<std::string> comando;
    std::string log;
};

struct ResultadoBarrido {
    std::vector<Fila> filas;
    std::vector<std::string> advertencias;
    std::vector<Compilacion> compilaciones;
};

using Progreso = std::function<void(std::size_t hecho, std::size_t total, const Fila&)>;

// Compila (si hay fuente), recorre todas las combinaciones y calcula las métricas.
// Lanza std::invalid_argument (configuración) o std::runtime_error (falla la compilación).
// Si `cancelar` pasa a true se detiene entre dos puntos y lanza std::runtime_error.
ResultadoBarrido ejecutar_barrido(const ConfigBarrido& config, const Progreso& progreso = {},
                                  const std::atomic<bool>* cancelar = nullptr);

// CSV: parámetros, tiempos (en config.unidad), claves del programa, speedup, eficiencia,
// métricas propias y error. Las celdas no calculables quedan vacías.
std::string barrido_a_csv(const ConfigBarrido& config, const ResultadoBarrido& resultado);

} // namespace informes
