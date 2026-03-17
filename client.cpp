// Simple interactive CLI client for the in-memory key-value store.
//
// Connects to the server over TCP, reads commands from stdin, sends them, and
// pretty-prints the RESP-encoded responses.
//
// Usage:  ./client [host [port]]
//         Defaults: host=127.0.0.1  port=6379

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>

static constexpr const char* DEFAULT_HOST = "127.0.0.1";
static constexpr int         DEFAULT_PORT = 6379;

// ── Buffered RESP reader ─────────────────────────────────────────────────────

// Reads exactly one complete RESP value from a socket and returns a
// human-readable string representation.
class RespReader {
public:
    explicit RespReader(int fd) : fd_(fd) {}

    // Read and decode one complete RESP value.  Returns "(disconnected)" on
    // connection loss.
    std::string readResponse() {
        const std::string line = readLine();
        if (line.empty()) return "(disconnected)";

        const char type    = line[0];
        const std::string  body = line.substr(1);

        switch (type) {
            case '+': return body;
            case '-': return "(error) " + body;
            case ':': return "(integer) " + body;
            case '$': {
                int len = 0;
                try { len = std::stoi(body); } catch (...) { return "(parse error)"; }
                if (len < 0) return "(nil)";
                const std::string data = readExact(len);
                return '"' + data + '"';
            }
            case '*': {
                int count = 0;
                try { count = std::stoi(body); } catch (...) { return "(parse error)"; }
                if (count < 0) return "(nil)";
                if (count == 0) return "(empty list or set)";
                std::string result;
                for (int i = 0; i < count; ++i) {
                    result += std::to_string(i + 1) + ") " + readResponse();
                    if (i + 1 < count) result += '\n';
                }
                return result;
            }
            default:
                return line;
        }
    }

private:
    int         fd_;
    std::string buf_;

    // Read bytes until \n is found, filling buf_ as needed.
    // Returns the line without the trailing \r\n.
    std::string readLine() {
        while (true) {
            const size_t pos = buf_.find('\n');
            if (pos != std::string::npos) {
                std::string line = buf_.substr(0, pos);
                buf_ = buf_.substr(pos + 1);
                if (!line.empty() && line.back() == '\r') line.pop_back();
                return line;
            }
            char tmp[256];
            const ssize_t n = recv(fd_, tmp, sizeof(tmp) - 1, 0);
            if (n <= 0) return "";
            tmp[n] = '\0';
            buf_ += tmp;
        }
    }

    // Read exactly `n` bytes (plus the trailing \r\n) from the socket.
    std::string readExact(int n) {
        // We need n bytes of payload + 2 bytes of \r\n.
        const int need = n + 2;
        while (static_cast<int>(buf_.size()) < need) {
            char tmp[256];
            const ssize_t r = recv(fd_, tmp, sizeof(tmp) - 1, 0);
            if (r <= 0) return "";
            tmp[r] = '\0';
            buf_ += tmp;
        }
        const std::string data = buf_.substr(0, n);
        buf_ = buf_.substr(need);  // consume payload + \r\n
        return data;
    }
};

// ── main ─────────────────────────────────────────────────────────────────────

int main(int argc, char* argv[]) {
    const char* host = DEFAULT_HOST;
    int         port = DEFAULT_PORT;

    if (argc >= 2) host = argv[1];
    if (argc >= 3) {
        try { port = std::stoi(argv[2]); }
        catch (...) { std::cerr << "Invalid port: " << argv[2] << "\n"; return 1; }
    }

    const int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) { perror("socket"); return 1; }

    struct sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port   = htons(port);
    if (inet_pton(AF_INET, host, &addr.sin_addr) <= 0) {
        std::cerr << "Invalid address: " << host << "\n";
        return 1;
    }

    if (connect(sock, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) < 0) {
        perror("connect");
        return 1;
    }

    std::cout << "Connected to " << host << ":" << port << "\n";
    std::cout << "Commands: SET key value | GET key | DEL key | "
                 "EXPIRE key seconds | KEYS | PING | QUIT\n\n";

    RespReader reader(sock);
    std::string line;

    while (true) {
        std::cout << "> " << std::flush;
        if (!std::getline(std::cin, line)) break;
        if (line.empty()) continue;

        const std::string to_send = line + "\n";
        if (send(sock, to_send.c_str(), to_send.size(), 0) < 0) {
            perror("send"); break;
        }

        std::cout << reader.readResponse() << "\n";

        // Detect QUIT to close cleanly.
        std::string first;
        for (char c : line) {
            if (c == ' ' || c == '\t') break;
            first += static_cast<char>(toupper(static_cast<unsigned char>(c)));
        }
        if (first == "QUIT") break;
    }

    close(sock);
    return 0;
}
