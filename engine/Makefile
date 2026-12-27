CXX ?= g++
CXXFLAGS = -std=c++17 -O2 -Wall -Wextra -pedantic -Iinclude
CORE = src/scheduler.cpp src/adaptive.cpp src/workload.cpp

all: livedisk

livedisk: $(CORE) src/main.cpp include/*.hpp
	$(CXX) $(CXXFLAGS) $(CORE) src/main.cpp -o $@

test_runner: $(CORE) tests/test_scheduler.cpp include/*.hpp
	$(CXX) $(CXXFLAGS) $(CORE) tests/test_scheduler.cpp -o $@

test: test_runner
	./test_runner

bench: livedisk
	./livedisk bench --runs 100 --out reports

clean:
	rm -rf livedisk test_runner reports
