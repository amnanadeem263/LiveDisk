#pragma once
#include <string>
#include <vector>

namespace livedisk {

struct Request {
    int id = 0;
    int cylinder = 0;
    double arrival_ms = 0.0;   // 0 = already waiting when the simulation starts
};

struct DiskConfig {
    int disk_size = 200;            // cylinders are 0 .. disk_size-1
    int head = 53;                  // initial head position
    bool up = true;                 // initial direction (true = towards higher cylinders)
    double seek_ms_per_cyl = 0.1;   // time to move one cylinder
    double return_factor = 1.0;     // C-LOOK return jump time, relative to a normal seek
};

enum class Algorithm { LOOK, CLOOK };

struct Served {
    Request request;
    double start_service_ms = 0.0;  // when the head reached the cylinder
    double waiting_ms = 0.0;        // start_service_ms - arrival_ms
    int seek_distance = 0;          // cylinders moved since the previous service
};

struct Metrics {
    long long total_movement = 0;   // includes C-LOOK return jumps
    double avg_seek_ms = 0.0;       // total seek time / number of requests
    double avg_wait_ms = 0.0;
    double max_wait_ms = 0.0;
};

struct Result {
    Algorithm algorithm = Algorithm::LOOK;
    std::vector<Served> order;
    std::vector<int> head_path;     // every position where the head stopped
    Metrics metrics;
};

const char* name(Algorithm a);
Result simulate(Algorithm a, const DiskConfig& cfg, std::vector<Request> requests);
void validate(const DiskConfig& cfg, const std::vector<Request>& requests);

}  // namespace livedisk
