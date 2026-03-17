CXX      = g++
CXXFLAGS = -std=c++17 -Wall -Wextra -O2 -pthread

# Default target builds all three executables.
.PHONY: all clean

all: server monitor client

# ── server ────────────────────────────────────────────────────────────────────
server: server.cpp lru_cache.cpp hashmap.h lru_cache.h
	$(CXX) $(CXXFLAGS) -o server server.cpp lru_cache.cpp

# ── monitor ───────────────────────────────────────────────────────────────────
monitor: monitor.cpp
	$(CXX) $(CXXFLAGS) -o monitor monitor.cpp

# ── client ────────────────────────────────────────────────────────────────────
client: client.cpp
	$(CXX) $(CXXFLAGS) -o client client.cpp

# ── clean ─────────────────────────────────────────────────────────────────────
clean:
	rm -f server monitor client
