#include "scheduler.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <set>
#include <stdexcept>
#include <utility>

namespace livedisk {

const char* name(Algorithm a) { return a == Algorithm::LOOK ? "LOOK" : "C-LOOK"; }

void validate(const DiskConfig& c, const std::vector<Request>& reqs) {
    if (c.disk_size < 2) throw std::invalid_argument("disk size must be at least 2");
    if (c.head < 0 || c.head >= c.disk_size) throw std::invalid_argument("head is outside the disk");
    if (!(c.seek_ms_per_cyl > 0)) throw std::invalid_argument("seek time per cylinder must be positive");
    if (!(c.return_factor >= 0)) throw std::invalid_argument("return factor cannot be negative");
    if (reqs.empty()) throw std::invalid_argument("request queue is empty");
    for (const auto& r : reqs) {
        if (r.cylinder < 0 || r.cylinder >= c.disk_size)
            throw std::invalid_argument("request cylinder " + std::to_string(r.cylinder) + " is outside the disk");
        if (!(r.arrival_ms >= 0) || !std::isfinite(r.arrival_ms))
            throw std::invalid_argument("arrival time must be a non-negative number");
    }
}

// Event-driven simulation. A request can only be chosen once it has arrived.
// The head moves one seek at a time; a request that arrives during a seek is
// considered at the next scheduling decision.
Result simulate(Algorithm algo, const DiskConfig& cfg, std::vector<Request> reqs) {
    validate(cfg, reqs);
    std::stable_sort(reqs.begin(), reqs.end(),
                     [](const Request& a, const Request& b) { return a.arrival_ms < b.arrival_ms; });

    Result res;
    res.algorithm = algo;
    res.head_path.push_back(cfg.head);

    std::set<std::pair<int, std::size_t>> pending;  // (cylinder, index in reqs)
    std::size_t next = 0;
    double now = 0.0, seek_total_ms = 0.0;
    int head = cfg.head;
    bool up = cfg.up;

    while (next < reqs.size() || !pending.empty()) {
        while (next < reqs.size() && reqs[next].arrival_ms <= now) {
            pending.insert({reqs[next].cylinder, next});
            ++next;
        }
        if (pending.empty()) {  // disk is idle until the next arrival
            now = reqs[next].arrival_ms;
            continue;
        }

        auto chosen = pending.end();
        bool is_return_jump = false;
        if (up) {
            chosen = pending.lower_bound({head, 0});  // nearest at or above the head
        } else {
            auto it = pending.upper_bound({head, reqs.size()});
            if (it != pending.begin()) {              // nearest at or below the head
                --it;
                chosen = pending.lower_bound({it->first, 0});  // oldest on that cylinder
            }
        }
        if (chosen == pending.end()) {  // nothing left in this direction
            if (algo == Algorithm::LOOK) {
                up = !up;
                continue;
            }
            // C-LOOK: jump to the far end and keep the same direction
            is_return_jump = true;
            chosen = up ? pending.begin() : pending.lower_bound({pending.rbegin()->first, 0});
        }

        const Request r = reqs[chosen->second];
        const int distance = std::abs(r.cylinder - head);
        const double seek_ms = distance * cfg.seek_ms_per_cyl * (is_return_jump ? cfg.return_factor : 1.0);
        now += seek_ms;
        seek_total_ms += seek_ms;
        head = r.cylinder;
        pending.erase(chosen);

        res.order.push_back({r, now, now - r.arrival_ms, distance});
        res.head_path.push_back(head);
        res.metrics.total_movement += distance;
    }

    const double n = static_cast<double>(res.order.size());
    double wait_sum = 0.0;
    for (const auto& s : res.order) {
        wait_sum += s.waiting_ms;
        res.metrics.max_wait_ms = std::max(res.metrics.max_wait_ms, s.waiting_ms);
    }
    res.metrics.avg_wait_ms = wait_sum / n;
    res.metrics.avg_seek_ms = seek_total_ms / n;
    return res;
}

}  // namespace livedisk
