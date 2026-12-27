#include <iostream>
#include <string>
#include <vector>

#include "adaptive.hpp"
#include "workload.hpp"

using namespace livedisk;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { ++failures; std::cerr << "FAIL line " << __LINE__ << ": " #x "\n"; } } while (0)

static std::vector<Request> queue(const std::vector<int>& c) {
    std::vector<Request> r;
    for (int x : c) r.push_back({static_cast<int>(r.size()) + 1, x, 0});
    return r;
}
static std::vector<int> order(const Result& r) {
    std::vector<int> o;
    for (const auto& s : r.order) o.push_back(s.request.cylinder);
    return o;
}

int main() {
    const auto q = queue({98, 183, 37, 122, 14, 124, 65, 67});  // textbook example, head 53
    DiskConfig c;

    auto look = simulate(Algorithm::LOOK, c, q);
    CHECK((order(look) == std::vector<int>{65, 67, 98, 122, 124, 183, 37, 14}));
    CHECK(look.metrics.total_movement == 299);

    auto clook = simulate(Algorithm::CLOOK, c, q);
    CHECK((order(clook) == std::vector<int>{65, 67, 98, 122, 124, 183, 14, 37}));
    CHECK(clook.metrics.total_movement == 322);

    c.up = false;
    CHECK(simulate(Algorithm::LOOK, c, q).metrics.total_movement == 208);
    CHECK((order(simulate(Algorithm::CLOOK, c, q)) == std::vector<int>{37, 14, 183, 124, 122, 98, 67, 65}));
    c.up = true;

    // A request cannot be served before it arrives.
    auto late = simulate(Algorithm::LOOK, c, {{1, 100, 0}, {2, 60, 1000}});
    CHECK((order(late) == std::vector<int>{100, 60}));
    CHECK(late.order[1].start_service_ms >= 1000);

    // Head already on a request, and duplicate cylinders.
    auto dup = simulate(Algorithm::CLOOK, c, queue({53, 53, 53}));
    CHECK(dup.metrics.total_movement == 0);
    CHECK(dup.order.front().request.id == 1);

    bool threw = false;
    try { simulate(Algorithm::LOOK, c, queue({500})); } catch (const std::exception&) { threw = true; }
    CHECK(threw);

    // Every generated request is served exactly once, in every scenario.
    for (const std::string k : {"uniform", "clustered", "bimodal", "sequential", "low", "high"})
        for (double gap : {0.0, 3.0})
            for (unsigned seed = 1; seed <= 50; ++seed) {
                const auto d = choose(c, generate(k, 60, c.disk_size, gap, seed));
                for (const Result* r : {&d.look, &d.clook}) {
                    std::vector<int> seen(61, 0);
                    for (const auto& s : r->order) { ++seen[s.request.id]; CHECK(s.waiting_ms >= -1e-9); }
                    for (int i = 1; i <= 60; ++i) CHECK(seen[i] == 1);
                }
            }

    std::cout << (failures ? "TESTS FAILED\n" : "All tests passed\n");
    return failures ? 1 : 0;
}
