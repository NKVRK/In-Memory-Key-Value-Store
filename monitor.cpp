// Monitor process for the in-memory key-value store.
//
// Reads log messages from the named pipe (FIFO) written by the server, stamps
// them with a wall-clock timestamp, prints them to stdout, and appends them to
// a log file.
//
// Start the monitor *before* the server so the FIFO open does not block.
// Usage:  ./monitor [log_file]   (default log file: /tmp/kvstore.log)

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>

static constexpr const char* FIFO_PATH    = "/tmp/kvstore.fifo";
static constexpr const char* DEFAULT_LOG  = "/tmp/kvstore.log";

static std::string timestamp() {
    time_t t = time(nullptr);
    char buf[32];
    struct tm* tm_info = localtime(&t);
    strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", tm_info);
    return buf;
}

int main(int argc, char* argv[]) {
    const char* log_path = (argc >= 2) ? argv[1] : DEFAULT_LOG;

    // Ensure the FIFO exists.
    if (mkfifo(FIFO_PATH, 0666) < 0 && errno != EEXIST) {
        perror("mkfifo");
    }

    std::ofstream log_file(log_path, std::ios::app);
    if (!log_file.is_open()) {
        std::cerr << "[monitor] Failed to open log file: " << log_path << "\n";
        return 1;
    }

    std::cout << "[monitor] Listening on " << FIFO_PATH << "\n";
    std::cout << "[monitor] Logging to    " << log_path  << "\n";
    std::cout << "[monitor] Waiting for server...\n";

    // Open the FIFO for reading.  This call blocks until a writer (the server)
    // opens the other end, which is the desired synchronisation point.
    int fifo_fd = open(FIFO_PATH, O_RDONLY);
    if (fifo_fd < 0) { perror("open fifo"); return 1; }

    std::cout << "[monitor] Server connected.  Forwarding log messages.\n";

    char buf[4096];
    std::string pending;

    while (true) {
        const ssize_t n = read(fifo_fd, buf, sizeof(buf) - 1);
        if (n <= 0) {
            // Writer side closed (server restarted or stopped).  Reopen so
            // we are ready for the next server instance.
            close(fifo_fd);
            std::cout << "[monitor] Server disconnected.  Waiting for reconnect...\n";
            fifo_fd = open(FIFO_PATH, O_RDONLY);
            if (fifo_fd < 0) { perror("reopen fifo"); break; }
            std::cout << "[monitor] Reconnected.\n";
            continue;
        }

        buf[n] = '\0';
        pending += buf;

        size_t pos;
        while ((pos = pending.find('\n')) != std::string::npos) {
            const std::string msg  = pending.substr(0, pos);
            pending = pending.substr(pos + 1);

            const std::string entry = "[" + timestamp() + "] " + msg;
            std::cout << entry << "\n";
            log_file  << entry << "\n";
            log_file.flush();
        }
    }

    close(fifo_fd);
    return 0;
}
