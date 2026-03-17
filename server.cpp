// TCP server for the in-memory key-value store.
//
// Clients connect over TCP (default port 6379) and send plain-text commands:
//   SET key value
//   GET key
//   DEL key
//   EXPIRE key seconds
//   KEYS
//   PING
//   QUIT
//
// Responses follow the Redis RESP protocol so that the bundled client.cpp
// can parse them, and so that standard Redis clients also work.
//
// A background thread evicts keys whose TTL has elapsed every 100 ms.
// Log messages are written to a named pipe (FIFO) so that the monitor
// process can read and persist them.

#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netinet/in.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include <chrono>
#include <iostream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "hashmap.h"
#include "lru_cache.h"

// ── Configuration ────────────────────────────────────────────────────────────

static constexpr int         PORT         = 6379;
static constexpr int         LRU_CAPACITY = 1000;
static constexpr const char* FIFO_PATH    = "/tmp/kvstore.fifo";

// ── Global state ─────────────────────────────────────────────────────────────

static std::mutex           g_mutex;
static LRUCache*            g_cache  = nullptr;
// Maps each key to its expiry time in milliseconds since the Unix epoch.
static HashMap<long long>*  g_ttl    = nullptr;
static int                  g_fifo_fd = -1;

// ── Helpers ──────────────────────────────────────────────────────────────────

static long long now_ms() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(
               system_clock::now().time_since_epoch())
        .count();
}

// Write a log line to the FIFO.  Failures are silently ignored so that the
// server keeps running even when the monitor is not attached.
static void log_message(const std::string& msg) {
    if (g_fifo_fd < 0) return;
    std::string line = msg + "\n";
    // write() on a non-blocking FIFO returns immediately on EAGAIN; we
    // intentionally discard partial-write errors for simplicity.
    ssize_t written = write(g_fifo_fd, line.c_str(), line.size());
    (void)written;
}

static std::string trim(const std::string& s) {
    const auto start = s.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return "";
    const auto end = s.find_last_not_of(" \t\r\n");
    return s.substr(start, end - start + 1);
}

// Split a string on whitespace, returning a vector of tokens.
static std::vector<std::string> split(const std::string& s) {
    std::vector<std::string> tokens;
    std::istringstream iss(s);
    std::string token;
    while (iss >> token) tokens.push_back(token);
    return tokens;
}

// ── TTL background thread ────────────────────────────────────────────────────

// Runs forever, waking every 100 ms to evict expired keys.
static void ttl_thread_func() {
    while (true) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        const long long now = now_ms();

        std::lock_guard<std::mutex> lock(g_mutex);
        std::vector<std::string> expired;
        for (const auto& key : g_ttl->keys()) {
            long long expiry = 0;
            if (g_ttl->get(key, expiry) && expiry <= now) {
                expired.push_back(key);
            }
        }
        for (const auto& key : expired) {
            g_cache->remove(key);
            g_ttl->remove(key);
            log_message("TTL expired: " + key);
        }
    }
}

// ── Command handler ──────────────────────────────────────────────────────────

// Process a single text line and return a RESP-encoded response string.
// The caller must NOT hold g_mutex when calling this function.
static std::string handle_command(const std::string& line) {
    const auto tokens = split(trim(line));
    if (tokens.empty()) return "";

    std::string cmd = tokens[0];
    for (auto& c : cmd) c = static_cast<char>(toupper(static_cast<unsigned char>(c)));

    std::lock_guard<std::mutex> lock(g_mutex);

    if (cmd == "SET") {
        if (tokens.size() < 3)
            return "-ERR wrong number of arguments for 'set'\r\n";

        const std::string& key = tokens[1];
        // Collect all remaining tokens as the value to support spaces.
        std::string value;
        for (size_t i = 2; i < tokens.size(); ++i) {
            if (i > 2) value += ' ';
            value += tokens[i];
        }

        std::string evicted;
        g_cache->put(key, value, &evicted);
        if (!evicted.empty()) g_ttl->remove(evicted);
        log_message("SET " + key + " = " + value);
        return "+OK\r\n";

    } else if (cmd == "GET") {
        if (tokens.size() < 2)
            return "-ERR wrong number of arguments for 'get'\r\n";

        const std::string& key = tokens[1];
        // Lazy expiry check.
        long long expiry = 0;
        if (g_ttl->get(key, expiry) && expiry <= now_ms()) {
            g_cache->remove(key);
            g_ttl->remove(key);
            return "$-1\r\n";
        }
        std::string value;
        if (g_cache->get(key, value)) {
            log_message("GET " + key + " = " + value);
            return "$" + std::to_string(value.size()) + "\r\n" + value + "\r\n";
        }
        return "$-1\r\n";

    } else if (cmd == "DEL") {
        if (tokens.size() < 2)
            return "-ERR wrong number of arguments for 'del'\r\n";

        const std::string& key = tokens[1];
        const bool deleted = g_cache->remove(key);
        g_ttl->remove(key);
        log_message("DEL " + key);
        return deleted ? ":1\r\n" : ":0\r\n";

    } else if (cmd == "EXPIRE") {
        if (tokens.size() < 3)
            return "-ERR wrong number of arguments for 'expire'\r\n";

        const std::string& key = tokens[1];
        int seconds = 0;
        try {
            seconds = std::stoi(tokens[2]);
        } catch (...) {
            return "-ERR value is not an integer or out of range\r\n";
        }
        if (seconds < 0)
            return "-ERR invalid expire time\r\n";

        // Reject if key is already expired or absent.
        long long expiry = 0;
        if (g_ttl->get(key, expiry) && expiry <= now_ms()) {
            g_cache->remove(key);
            g_ttl->remove(key);
            return ":0\r\n";
        }
        if (!g_cache->contains(key)) return ":0\r\n";

        g_ttl->insert(key, now_ms() + static_cast<long long>(seconds) * 1000);
        log_message("EXPIRE " + key + " in " + tokens[2] + "s");
        return ":1\r\n";

    } else if (cmd == "KEYS") {
        const long long now = now_ms();
        std::vector<std::string> all = g_cache->keys();
        std::vector<std::string> valid;
        for (const auto& k : all) {
            long long exp = 0;
            if (g_ttl->get(k, exp) && exp <= now) continue;
            valid.push_back(k);
        }
        std::string resp = "*" + std::to_string(valid.size()) + "\r\n";
        for (const auto& k : valid) {
            resp += "$" + std::to_string(k.size()) + "\r\n" + k + "\r\n";
        }
        log_message("KEYS -> " + std::to_string(valid.size()) + " key(s)");
        return resp;

    } else if (cmd == "PING") {
        return "+PONG\r\n";

    } else if (cmd == "QUIT") {
        return "+OK\r\n";
    }

    return "-ERR unknown command '" + tokens[0] + "'\r\n";
}

// ── Client handler ───────────────────────────────────────────────────────────

static void client_handler(int client_fd) {
    char buf[4096];
    std::string pending;  // incomplete line buffer

    while (true) {
        const ssize_t n = recv(client_fd, buf, sizeof(buf) - 1, 0);
        if (n <= 0) break;
        buf[n] = '\0';
        pending += buf;

        // Process complete lines (terminated by \n).
        size_t pos;
        while ((pos = pending.find('\n')) != std::string::npos) {
            const std::string line = pending.substr(0, pos + 1);
            pending = pending.substr(pos + 1);

            const std::string response = handle_command(line);
            if (!response.empty()) {
                if (send(client_fd, response.c_str(), response.size(), 0) < 0)
                    goto done;
            }

            // Close connection after QUIT.
            const auto tokens = split(trim(line));
            if (!tokens.empty()) {
                std::string first = tokens[0];
                for (auto& c : first)
                    c = static_cast<char>(toupper(static_cast<unsigned char>(c)));
                if (first == "QUIT") goto done;
            }
        }
    }

done:
    close(client_fd);
}

// ── main ─────────────────────────────────────────────────────────────────────

int main() {
    signal(SIGPIPE, SIG_IGN);

    g_cache = new LRUCache(LRU_CAPACITY);
    g_ttl   = new HashMap<long long>();

    // Create the FIFO if it does not yet exist.
    if (mkfifo(FIFO_PATH, 0666) < 0 && errno != EEXIST) {
        perror("mkfifo");
    }
    // Open non-blocking so the server starts even when the monitor is absent.
    g_fifo_fd = open(FIFO_PATH, O_WRONLY | O_NONBLOCK);
    if (g_fifo_fd < 0) {
        std::cerr << "[server] Warning: monitor not running; "
                     "logging to FIFO disabled.\n";
    }

    // Start the TTL eviction background thread.
    std::thread ttl_thread(ttl_thread_func);
    ttl_thread.detach();

    // Create and bind the TCP socket.
    const int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd < 0) { perror("socket"); return 1; }

    int opt = 1;
    if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) {
        perror("setsockopt SO_REUSEADDR");
    }

    struct sockaddr_in addr{};
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port        = htons(PORT);

    if (bind(server_fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) < 0) {
        perror("bind"); return 1;
    }
    if (listen(server_fd, 128) < 0) { perror("listen"); return 1; }

    std::cout << "[server] Listening on port " << PORT << "\n";
    log_message("Server started on port " + std::to_string(PORT));

    while (true) {
        struct sockaddr_in client_addr{};
        socklen_t client_len = sizeof(client_addr);
        const int client_fd = accept(
            server_fd,
            reinterpret_cast<struct sockaddr*>(&client_addr),
            &client_len);
        if (client_fd < 0) { perror("accept"); continue; }

        char client_ip[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &client_addr.sin_addr, client_ip, INET_ADDRSTRLEN);
        std::cout << "[server] Client connected: " << client_ip << "\n";
        log_message(std::string("Client connected: ") + client_ip);

        std::thread(client_handler, client_fd).detach();
    }

    return 0;
}
