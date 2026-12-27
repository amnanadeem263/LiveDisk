#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>

#include "adaptive.hpp"
#include "workload.hpp"

using namespace livedisk;
using Options = std::map<std::string, std::string>;

static const char* USAGE = R"(LiveDisk - adaptive LOOK / C-LOOK scheduler

  livedisk run    [--requests 98,183,37 | --workload uniform --count 40] [options]
  livedisk bench  [--runs 100] [--out reports] [options]

Options:
  --disk 200          number of cylinders
  --head 53           initial head position
  --dir up|down       initial direction
  --requests LIST     cylinder or cylinder@arrival_ms, comma separated
  --workload KIND     uniform|clustered|bimodal|sequential|low|high
  --count 40          requests to generate
  --gap 0             mean time between arrivals in ms (0 = all queued at start)
  --seed 1
  --seek 0.1          ms per cylinder
  --return-factor 1   time cost of the C-LOOK return jump (1 = normal seek)
  --wm 0.5 --wa 0.3 --wx 0.2   weights: movement, average wait, maximum wait
  --json              print JSON
  --csv FILE          write the service order of both algorithms
)";

static double num(const Options& o, const std::string& k, double def) {
    const auto it = o.find(k);
    if (it == o.end()) return def;
    std::size_t used = 0;
    double v = 0;
    try { v = std::stod(it->second, &used); } catch (const std::exception&) { used = 0; }
    if (used == 0 || used != it->second.size()) throw std::invalid_argument("bad number for --" + k);
    return v;
}
static int whole(const Options& o, const std::string& k, int def) {
    const double v = num(o, k, def);
    if (!(v >= -2e9 && v <= 2e9) || v != static_cast<int>(v))
        throw std::invalid_argument("--" + k + " must be a whole number");
    return static_cast<int>(v);
}
static std::string str(const Options& o, const std::string& k, const std::string& def) {
    const auto it = o.find(k);
    return it == o.end() ? def : it->second;
}

static std::vector<Request> parse_requests(const std::string& text) {
    std::vector<Request> out;
    std::stringstream ss(text);
    std::string item;
    while (std::getline(ss, item, ',')) {
        const auto at = item.find('@');
        Options o{{"requests", item.substr(0, at)}};
        if (at != std::string::npos) o["arrival"] = item.substr(at + 1);
        out.push_back({static_cast<int>(out.size()) + 1, whole(o, "requests", 0), num(o, "arrival", 0)});
    }
    return out;
}

static void json_result(std::ostream& os, const Result& r, double score) {
    const auto& m = r.metrics;
    os << "{\"algorithm\":\"" << name(r.algorithm) << "\",\"score\":" << score
       << ",\"metrics\":{\"total_movement\":" << m.total_movement << ",\"avg_seek_ms\":" << m.avg_seek_ms
       << ",\"avg_wait_ms\":" << m.avg_wait_ms << ",\"max_wait_ms\":" << m.max_wait_ms << "},\"head_path\":[";
    for (std::size_t i = 0; i < r.head_path.size(); ++i) os << (i ? "," : "") << r.head_path[i];
    os << "],\"order\":[";
    for (std::size_t i = 0; i < r.order.size(); ++i) {
        const auto& s = r.order[i];
        os << (i ? "," : "") << "{\"id\":" << s.request.id << ",\"cylinder\":" << s.request.cylinder
           << ",\"arrival_ms\":" << s.request.arrival_ms << ",\"served_ms\":" << s.start_service_ms
           << ",\"waiting_ms\":" << s.waiting_ms << ",\"seek\":" << s.seek_distance << "}";
    }
    os << "]}";
}

static std::ofstream open_out(const std::string& path) {
    std::ofstream f(path);
    if (!f) throw std::runtime_error("cannot write " + path);
    f << std::fixed << std::setprecision(3);
    return f;
}

static void write_order_csv(const std::string& path, const Decision& d) {
    auto f = open_out(path);
    f << "algorithm,step,request_id,cylinder,arrival_ms,served_ms,waiting_ms,seek_cylinders\n";
    for (const Result* r : {&d.look, &d.clook})
        for (std::size_t i = 0; i < r->order.size(); ++i) {
            const auto& s = r->order[i];
            f << name(r->algorithm) << ',' << i + 1 << ',' << s.request.id << ',' << s.request.cylinder << ','
              << s.request.arrival_ms << ',' << s.start_service_ms << ',' << s.waiting_ms << ','
              << s.seek_distance << '\n';
        }
}

static DiskConfig config_from(const Options& o) {
    DiskConfig c;
    c.disk_size = whole(o, "disk", 200);
    c.head = whole(o, "head", 53);
    const std::string dir = str(o, "dir", "up");
    if (dir != "up" && dir != "down") throw std::invalid_argument("--dir must be up or down");
    c.up = dir == "up";
    c.seek_ms_per_cyl = num(o, "seek", 0.1);
    c.return_factor = num(o, "return-factor", 1.0);
    return c;
}

// Runs every scenario many times with a random head position and writes two CSV files.
static void bench(const Options& o) {
    const int runs = whole(o, "runs", 100);
    if (runs < 1 || runs > 10000) throw std::invalid_argument("--runs must be 1..10000");
    const int count = whole(o, "count", 50);
    const Weights w{num(o, "wm", 0.5), num(o, "wa", 0.3), num(o, "wx", 0.2)};
    const std::string dir = str(o, "out", "reports");
    std::filesystem::create_directories(dir);

    auto detail = open_out(dir + "/runs.csv");
    detail << "workload,gap_ms,return_factor,seed,head,selected,look_movement,clook_movement,"
              "look_avg_wait,clook_avg_wait,look_max_wait,clook_max_wait\n";
    auto summary = open_out(dir + "/summary.csv");
    summary << "workload,gap_ms,return_factor,runs,look_selected,clook_selected,look_movement,"
               "clook_movement,look_avg_wait,clook_avg_wait,look_max_wait,clook_max_wait\n";

    std::cout << "workload    gap  return  LOOK wins  C-LOOK wins\n";
    for (const std::string kind : {"uniform", "clustered", "bimodal", "sequential", "low", "high"})
        for (double gap : {0.0, 1.0, 5.0})
            for (double rf : {1.0, 0.3}) {
                int look_wins = 0;
                double sum[6] = {};
                for (int seed = 1; seed <= runs; ++seed) {
                    DiskConfig c = config_from(o);
                    c.return_factor = rf;
                    c.head = static_cast<int>((seed * 7919LL) % c.disk_size);
                    const Decision d = choose(c, generate(kind, count, c.disk_size, gap, seed), w);
                    const auto &l = d.look.metrics, &k = d.clook.metrics;
                    const double v[6] = {double(l.total_movement), double(k.total_movement),
                                         l.avg_wait_ms, k.avg_wait_ms, l.max_wait_ms, k.max_wait_ms};
                    look_wins += d.selected == Algorithm::LOOK;
                    detail << kind << ',' << gap << ',' << rf << ',' << seed << ',' << c.head << ','
                           << name(d.selected);
                    for (int i = 0; i < 6; ++i) { detail << ',' << v[i]; sum[i] += v[i]; }
                    detail << '\n';
                }
                summary << kind << ',' << gap << ',' << rf << ',' << runs << ',' << look_wins << ','
                        << runs - look_wins;
                for (double s : sum) summary << ',' << s / runs;
                summary << '\n';
                std::cout << std::left << std::setw(12) << kind << std::setw(5) << gap << std::setw(8) << rf
                          << std::setw(11) << look_wins << runs - look_wins << '\n';
            }
    std::cout << "\nWritten: " << dir << "/summary.csv and " << dir << "/runs.csv\n";
}

int main(int argc, char** argv) {
    try {
        if (argc < 2) { std::cout << USAGE; return 1; }
        const std::string cmd = argv[1];
        Options o;
        for (int i = 2; i < argc; ++i) {
            const std::string a = argv[i];
            if (a.rfind("--", 0) != 0) throw std::invalid_argument("unexpected argument: " + a);
            if (a == "--json") { o["json"] = "1"; continue; }
            if (i + 1 >= argc) throw std::invalid_argument("missing value for " + a);
            o[a.substr(2)] = argv[++i];
        }
        if (cmd == "bench") { bench(o); return 0; }
        if (cmd != "run") { std::cout << USAGE; return 1; }

        const DiskConfig cfg = config_from(o);
        const auto reqs = o.count("requests")
            ? parse_requests(o["requests"])
            : generate(str(o, "workload", "uniform"), whole(o, "count", 40), cfg.disk_size,
                       num(o, "gap", 0), static_cast<unsigned>(whole(o, "seed", 1)));
        const Decision d = choose(cfg, reqs, {num(o, "wm", 0.5), num(o, "wa", 0.3), num(o, "wx", 0.2)});
        const Profile p = analyze(cfg, reqs);
        if (o.count("csv")) write_order_csv(o["csv"], d);

        if (o.count("json")) {
            std::cout << std::setprecision(10) << "{\"profile\":{\"count\":" << p.count << ",\"mean\":" << p.mean
                      << ",\"stddev\":" << p.stddev << ",\"fraction_above_head\":" << p.fraction_above_head
                      << ",\"arrival_span_ms\":" << p.arrival_span_ms << ",\"label\":\"" << p.label
                      << "\"},\"selected\":\"" << name(d.selected) << "\",\"reason\":\"" << d.reason
                      << "\",\"results\":[";
            json_result(std::cout, d.look, d.look_score);
            std::cout << ',';
            json_result(std::cout, d.clook, d.clook_score);
            std::cout << "]}\n";
            return 0;
        }
        std::cout << std::fixed << std::setprecision(2) << "Workload: " << p.count << " requests, "
                  << p.label << "\n\n";
        for (const Result* r : {&d.look, &d.clook}) {
            const auto& m = r->metrics;
            std::cout << name(r->algorithm) << "\n  order:          ";
            for (const auto& s : r->order) std::cout << s.request.cylinder << ' ';
            std::cout << "\n  head movement:  " << m.total_movement << " cylinders"
                      << "\n  avg seek time:  " << m.avg_seek_ms << " ms"
                      << "\n  avg wait:       " << m.avg_wait_ms << " ms"
                      << "\n  max wait:       " << m.max_wait_ms << " ms\n\n";
        }
        std::cout << "Selected: " << name(d.selected) << "\nReason:   " << d.reason << '\n';
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "error: " << e.what() << '\n';
        return 2;
    }
}
