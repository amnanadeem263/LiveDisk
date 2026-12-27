#include "workload.hpp"

#include <algorithm>
#include <cmath>
#include <random>
#include <stdexcept>

namespace livedisk {

std::vector<Request> generate(const std::string& kind, int count, int disk_size,
                              double mean_gap, unsigned seed) {
    if (count < 1 || count > 100000) throw std::invalid_argument("count must be 1..100000");
    if (disk_size < 2) throw std::invalid_argument("disk size must be at least 2");
    if (!(mean_gap >= 0)) throw std::invalid_argument("inter-arrival time cannot be negative");

    std::mt19937 rng(seed);
    const int last = disk_size - 1;
    auto uniform = [&](int lo, int hi) { return std::uniform_int_distribution<int>(lo, hi)(rng); };
    auto normal = [&](double mean, double sd) {
        const double v = std::normal_distribution<double>(mean, sd)(rng);
        return std::clamp(static_cast<int>(std::lround(v)), 0, last);
    };

    const int centre = uniform(last / 5, last * 4 / 5);
    int cursor = uniform(0, last / 4);
    double now = 0.0;
    std::vector<Request> out;
    for (int i = 0; i < count; ++i) {
        int c = 0;
        if (kind == "uniform") c = uniform(0, last);
        else if (kind == "clustered") c = normal(centre, disk_size * 0.05);
        else if (kind == "bimodal") c = normal(uniform(0, 1) ? last * 0.15 : last * 0.85, disk_size * 0.05);
        else if (kind == "sequential") { cursor = (cursor + uniform(1, std::max(1, disk_size / 50))) % disk_size; c = cursor; }
        else if (kind == "low") c = uniform(0, last / 4);
        else if (kind == "high") c = uniform(last * 3 / 4, last);
        else throw std::invalid_argument("unknown workload kind: " + kind);

        if (i > 0 && mean_gap > 0) now += std::exponential_distribution<double>(1.0 / mean_gap)(rng);
        out.push_back({i + 1, c, now});
    }
    return out;
}

Profile analyze(const DiskConfig& cfg, const std::vector<Request>& reqs) {
    Profile p;
    p.count = static_cast<int>(reqs.size());
    if (reqs.empty()) return p;
    std::vector<int> cyl;
    for (const auto& r : reqs) {
        cyl.push_back(r.cylinder);
        p.mean += r.cylinder;
        p.fraction_above_head += r.cylinder >= cfg.head;
        p.arrival_span_ms = std::max(p.arrival_span_ms, r.arrival_ms);
    }
    p.mean /= p.count;
    p.fraction_above_head /= p.count;
    for (int c : cyl) p.stddev += (c - p.mean) * (c - p.mean);
    p.stddev = std::sqrt(p.stddev / p.count);

    int ascending = 0;
    for (std::size_t i = 1; i < cyl.size(); ++i)
        ascending += cyl[i] >= cyl[i - 1] && cyl[i] - cyl[i - 1] <= cfg.disk_size / 20;
    std::sort(cyl.begin(), cyl.end());
    int widest = 0;
    for (std::size_t i = 1; i < cyl.size(); ++i) widest = std::max(widest, cyl[i] - cyl[i - 1]);

    if (p.count > 3 && ascending >= 0.7 * (p.count - 1)) p.label = "sequential-like";
    else if (p.stddev < cfg.disk_size * 0.10) p.label = "clustered";
    else if (widest > cfg.disk_size * 0.35) p.label = "bimodal";
    else p.label = "spread";
    return p;
}

}  // namespace livedisk
