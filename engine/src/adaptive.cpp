#include "adaptive.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace livedisk {

// Each metric is divided by the larger of the two values, so all three are on a 0..1 scale.
static double ratio(double mine, double other) {
    const double top = std::max(mine, other);
    return top > 0 ? mine / top : 0.0;
}

static double score(const Metrics& m, const Metrics& o, const Weights& w) {
    return (w.movement * ratio(static_cast<double>(m.total_movement), static_cast<double>(o.total_movement)) +
            w.avg_wait * ratio(m.avg_wait_ms, o.avg_wait_ms) +
            w.max_wait * ratio(m.max_wait_ms, o.max_wait_ms)) /
           (w.movement + w.avg_wait + w.max_wait);
}

Decision choose(const DiskConfig& cfg, const std::vector<Request>& reqs, const Weights& w) {
    if (!(w.movement >= 0 && w.avg_wait >= 0 && w.max_wait >= 0) ||
        !(w.movement + w.avg_wait + w.max_wait > 0))
        throw std::invalid_argument("weights must be non-negative and not all zero");

    Decision d;
    d.look = simulate(Algorithm::LOOK, cfg, reqs);
    d.clook = simulate(Algorithm::CLOOK, cfg, reqs);
    d.look_score = score(d.look.metrics, d.clook.metrics, w);
    d.clook_score = score(d.clook.metrics, d.look.metrics, w);

    if (std::abs(d.look_score - d.clook_score) < 1e-9) {
        d.selected = Algorithm::LOOK;
        d.reason = "Both scored the same; LOOK is the default on a tie.";
    } else {
        d.selected = d.look_score < d.clook_score ? Algorithm::LOOK : Algorithm::CLOOK;
        const Metrics& win = d.selected == Algorithm::LOOK ? d.look.metrics : d.clook.metrics;
        const Metrics& lose = d.selected == Algorithm::LOOK ? d.clook.metrics : d.look.metrics;
        std::string better;
        auto add = [&](const char* text) { better += (better.empty() ? "" : ", ") + std::string(text); };
        if (win.total_movement < lose.total_movement) add("head movement");
        if (win.avg_wait_ms < lose.avg_wait_ms) add("average wait");
        if (win.max_wait_ms < lose.max_wait_ms) add("maximum wait");
        d.reason = std::string(name(d.selected)) + " has the lower weighted score; it is better on " + better + ".";
    }
    return d;
}

}  // namespace livedisk
