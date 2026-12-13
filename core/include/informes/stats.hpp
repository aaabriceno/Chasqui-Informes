#pragma once
#include <cstddef>
#include <vector>

namespace informes {

struct Summary {
    std::size_t n = 0;
    double mean = 0, median = 0, stddev = 0, min = 0, max = 0;
};

// stddev es la desviación muestral (n-1); con una sola muestra vale 0.
Summary summarize(std::vector<double> values);

} // namespace informes
