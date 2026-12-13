#include "informes/stats.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace informes {

Summary summarize(std::vector<double> v) {
    Summary s;
    s.n = v.size();
    if (v.empty()) return s;
    std::sort(v.begin(), v.end());
    s.min = v.front();
    s.max = v.back();
    s.mean = std::accumulate(v.begin(), v.end(), 0.0) / static_cast<double>(v.size());
    const std::size_t mid = v.size() / 2;
    s.median = (v.size() % 2 == 1) ? v[mid] : (v[mid - 1] + v[mid]) / 2.0;
    if (v.size() > 1) {
        double acc = 0;
        for (double x : v) acc += (x - s.mean) * (x - s.mean);
        s.stddev = std::sqrt(acc / static_cast<double>(v.size() - 1));
    }
    return s;
}

} // namespace informes
