# kvcached

An in-memory key value store written in C++17 for Linux. Clients send commands over TCP. A thread pool executes commands against a shared store, and the least recently used key is evicted when the store reaches capacity.

## Build and run

Requires a C++17 compiler, Make, and POSIX threads. Python 3 is needed for the server tests.

```sh
make
./kvcached
```

The default port is 5050, capacity is 1024 keys, and worker count follows the available hardware threads up to 32. These can be changed with positional arguments:

```sh
./kvcached 5050 10000 8
```

The server listens on all IPv4 interfaces. Data exists only in memory and is lost when the process exits. Capacity counts keys rather than bytes. There is no authentication or encryption.

## Commands

Send one command per connection, terminated by a newline. The server returns a newline-terminated response and closes the connection. CRLF is also accepted. A client can instead finish a command by shutting down the write side of its connection.

| Command | Response |
| --- | --- |
| `SET key value` | `Success` |
| `GET key` | The stored value, or `Failed to get` |
| `DELETE key` | `Success`, or `Failed to delete` |

```sh
printf 'SET name Abdi\n' | nc 127.0.0.1 5050
printf 'GET name\n' | nc 127.0.0.1 5050
printf 'DELETE name\n' | nc 127.0.0.1 5050
```

Commands are case sensitive. Keys cannot contain whitespace. Values can contain spaces and tabs; surrounding whitespace is trimmed. Empty keys and values, embedded newlines, and null bytes are rejected. Invalid input returns `Invalid command`. Values matching an error response are returned verbatim.

Requests can contain up to 65536 bytes before the newline, including the command and key. Larger requests return `Command too large`. Connections have five seconds to finish sending a request. Up to 1024 incomplete requests and 1024 queued tasks are allowed; excess requests receive `Server busy`. Responses have a two-second socket send timeout.

Both reads and writes refresh a key's LRU position. Updating an existing key succeeds and does not evict another key. Concurrent commands execute in worker order; clients should wait for a response before sending a dependent command on another connection.

Stop with Ctrl+C or SIGTERM. Incomplete connections close and queued commands finish before the workers exit.

## Tests

```sh
make test
```

Tests cover parsing, updates, deletion, LRU eviction against a reference model, concurrent access, worker shutdown, TCP fragmentation, request limits, disconnected clients, and server shutdown.

```sh
make clean
```
