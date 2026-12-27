#pragma once
#include <string>
#include "scheduler.hpp"

namespace livedisk {

struct Weights {          // performance objective (lower score wins)
    double movement = 0.5;
    double avg_wait = 0.3;
    double max_wait = 0.2;
};

struct Decision {
    Result look;
    Result clook;
    Algorithm selected = Algorithm::LOOK;
    double look_score = 0.0;
    double clook_score = 0.0;
    std::string reason;
};

Decision choose(const DiskConfig& cfg, const std::vector<Request>& reqs, const Weights& w = {});

}  // namespace livedisk
