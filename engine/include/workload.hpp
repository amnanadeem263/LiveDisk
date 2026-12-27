#pragma once
#include <string>
#include <vector>
#include "scheduler.hpp"

namespace livedisk {

struct Profile {
    int count = 0;
    double mean = 0.0;
    double stddev = 0.0;
    double fraction_above_head = 0.0;
    double arrival_span_ms = 0.0;
    std::string label;   // clustered / bimodal / sequential-like / spread
};

// kinds: uniform, clustered, bimodal, sequential, low, high
std::vector<Request> generate(const std::string& kind, int count, int disk_size,
                              double mean_interarrival_ms, unsigned seed);
Profile analyze(const DiskConfig& cfg, const std::vector<Request>& reqs);

}  // namespace livedisk
