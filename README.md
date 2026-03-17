# In-Memory Key-Value Store

A Redis-inspired in-memory key-value store built in **C++17** from scratch.

## Features

| Component | Details |
|-----------|---------|
| **Custom hash map** | Separate chaining with FNV-1a hashing, O(1) average GET / SET / DEL |
| **LRU cache** | Doubly linked list + hash map — evicts the least recently used key when capacity is reached |
| **TTL expiry** | Background thread wakes every 100 ms and removes expired keys; lazy expiry also checked on GET |
| **TCP server** | POSIX sockets, one detached `std::thread` per client |
| **IPC monitor** | Named pipe (FIFO) between server and a separate monitor process; monitor appends timestamped log entries to a file |

## File structure

```
hashmap.h / hashmap.cpp   — template hash map with separate chaining
lru_cache.h / lru_cache.cpp — LRU eviction cache
server.cpp                — TCP server, command parser, TTL background thread
monitor.cpp               — FIFO log-listener process
client.cpp                — interactive CLI client
Makefile                  — build rules
```

## Build

Requires **g++ ≥ 7** with C++17 support on Linux.

```bash
make          # builds ./server  ./monitor  ./client
make clean    # removes the binaries
```

## Running

### 1 — Start the monitor (optional, but recommended first)

```bash
./monitor                     # logs to /tmp/kvstore.log  (default)
./monitor /path/to/my.log     # custom log file
```

The monitor blocks on the FIFO until the server connects, then forwards every
log line with a wall-clock timestamp.

### 2 — Start the server

```bash
./server
```

Listens on **port 6379**.  
Creates `/tmp/kvstore.fifo` if needed, then opens it for writing so log messages reach the monitor.  
If the monitor is not running the server still starts; logging is simply disabled.

### 3 — Connect with the client

```bash
./client                      # connects to 127.0.0.1:6379
./client 192.168.1.10         # custom host
./client 192.168.1.10 7000    # custom host and port
```

You can also use any Redis client or `nc` (netcat):

```bash
printf 'SET name Alice\n' | nc 127.0.0.1 6379
```

## Supported commands

| Command | Response | Description |
|---------|----------|-------------|
| `SET key value` | `+OK` | Store a value (value may contain spaces) |
| `GET key` | bulk string or `(nil)` | Retrieve a value |
| `DEL key` | integer 1 or 0 | Delete a key |
| `EXPIRE key seconds` | integer 1 or 0 | Auto-delete the key after N seconds |
| `KEYS` | array | List all non-expired keys |
| `PING` | `+PONG` | Health-check |
| `QUIT` | `+OK` | Disconnect |

Responses follow the [Redis RESP protocol](https://redis.io/docs/reference/protocol-spec/).

## Example session

```
$ ./client
Connected to 127.0.0.1:6379
Commands: SET key value | GET key | DEL key | EXPIRE key seconds | KEYS | PING | QUIT

> SET name Alice
OK
> GET name
"Alice"
> SET counter 42
OK
> KEYS
1) "name"
2) "counter"
> EXPIRE name 5
(integer) 1
> DEL counter
(integer) 1
> GET counter
(nil)
> PING
PONG
> QUIT
OK
```

## Configuration (compile-time)

| Constant | File | Default | Meaning |
|----------|------|---------|---------|
| `PORT` | `server.cpp` | `6379` | TCP listen port |
| `LRU_CAPACITY` | `server.cpp` | `1000` | Max keys before LRU eviction |
| `FIFO_PATH` | `server.cpp` / `monitor.cpp` | `/tmp/kvstore.fifo` | IPC named pipe path |

## Technical notes

- **Thread safety** — a single `std::mutex` protects both the LRU cache and the TTL map; each client thread and the TTL background thread acquire this lock per operation.
- **LRU eviction** — when a new key is inserted and the cache is full, the tail of the doubly linked list (the least recently accessed entry) is evicted and its TTL entry is also removed.
- **Lazy expiry** — `GET` and `EXPIRE` check the TTL map inline and evict immediately, in addition to the periodic background sweep.
- **FIFO reconnection** — if the server restarts the monitor automatically reopens the FIFO and resumes forwarding without needing to be restarted.