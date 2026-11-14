#include "server.h"
#include "instruction.h"
#include "kvstore.h"
#include "thread_pool.h"

#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <exception>
#include <fcntl.h>
#include <iostream>
#include <memory>
#include <netinet/in.h>
#include <poll.h>
#include <string>
#include <sys/socket.h>
#include <unistd.h>
#include <utility>
#include <vector>


namespace{
    volatile std::sig_atomic_t running {1};

    class Socket{
        public:
            const int fd;

            explicit Socket(int socket) : fd {socket} {}
            ~Socket(){
                if (fd != -1){
                    close(fd);
                }
            }

            Socket(const Socket&) = delete;
            Socket& operator=(const Socket&) = delete;
    };

    struct Client{
        std::shared_ptr<Socket> socket;
        std::string query {};
        std::chrono::steady_clock::time_point connected = std::chrono::steady_clock::now();
    };

    void signal_handler(int){
        running = 0;
    }

    void send_result(int socket, std::string_view result){
        while (!result.empty()){
            auto bytes_sent = send(socket, result.data(), result.size(), MSG_NOSIGNAL);

            if (bytes_sent == -1 && errno == EINTR){
                continue;
            }

            if (bytes_sent <= 0){
                return;
            }

            result.remove_prefix(static_cast<std::size_t>(bytes_sent));
        }
    }

    void execute_query(KVStore& store, int socket, std::string_view query){
        Command command {};
        command.socket = socket;

        if (!parse_and_validate_query(query, &command)){
            send_result(socket, "Invalid command\n");
            return;
        }

        std::string result {};

        switch (command.opcode){
            case Opcodes::SET:
                store.set(std::move(command.key), std::move(command.value));
                result = "Success";
                break;

            case Opcodes::GET:
                if (store.get(std::move(command.key), &result) != 0){
                    result = "Failed to get";
                }
                break;

            case Opcodes::DELETE:
                result = store.remove(std::move(command.key)) == 0 ? "Success" : "Failed to delete";
                break;
        }

        result += '\n';
        send_result(socket, result);
    }
}


int run_server(int port, int capacity, unsigned int cores){
    KVStore store {capacity};
    ThreadPool workers {cores};
    Socket main_sock {socket(AF_INET, SOCK_STREAM, 0)};

    if (main_sock.fd == -1){
        std::perror("Failed to initialize main socket");
        return 1;
    }

    int reuse {1};

    if (setsockopt(main_sock.fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) == -1 ||
        fcntl(main_sock.fd, F_SETFL, O_NONBLOCK) == -1){
        std::perror("Failed to configure main socket");
        return 1;
    }

    sockaddr_in address {};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = htons(static_cast<unsigned short>(port));

    if (bind(main_sock.fd, reinterpret_cast<sockaddr *>(&address), sizeof(address)) == -1){
        std::perror("Failed to bind socket");
        return 1;
    }

    if (listen(main_sock.fd, 128) == -1){
        std::perror("Failed to listen at socket");
        return 1;
    }

    running = 1;
    struct sigaction action {};
    action.sa_handler = signal_handler;
    sigemptyset(&action.sa_mask);

    if (sigaction(SIGINT, &action, nullptr) == -1 ||
        sigaction(SIGTERM, &action, nullptr) == -1){
        std::perror("Failed to configure signal handlers");
        return 1;
    }

    std::vector<Client> clients {};
    int status {0};
    std::cout << "Listening on port " << port << " with capacity " << capacity << "\n" << std::flush;

    while (running){
        std::vector<pollfd> listeners {{main_sock.fd, POLLIN, 0}};

        for (const auto& client : clients){
            listeners.push_back({client.socket->fd, POLLIN, 0});
        }

        int poll_res = poll(listeners.data(), listeners.size(), 100);

        if (poll_res == -1){
            if (errno == EINTR){
                continue;
            }

            std::perror("Failed to poll sockets");
            status = 1;
            break;
        }

        if (!running){
            break;
        }

        for (std::size_t i = clients.size(); i > 0; --i){
            auto index = i - 1;
            auto& client = clients[index];
            auto events = listeners[index + 1].revents;
            bool finished {false};
            bool disconnected {false};

            if (events & (POLLIN | POLLHUP)){
                char buffer[4096];
                auto bytes_received = recv(client.socket->fd, buffer, sizeof(buffer), MSG_DONTWAIT);

                if (bytes_received > 0){
                    client.query.append(buffer, static_cast<std::size_t>(bytes_received));
                }
                else if (bytes_received == 0){
                    finished = true;
                }
                else if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR){
                    disconnected = true;
                }
            }

            auto newline = client.query.find('\n');

            if (newline != std::string::npos){
                client.query.resize(newline);
                finished = true;
            }

            if (client.query.size() > 65536){
                send_result(client.socket->fd, "Command too large\n");
                disconnected = true;
            }

            if (events & (POLLERR | POLLNVAL)){
                disconnected = true;
            }

            if (std::chrono::steady_clock::now() - client.connected >= std::chrono::seconds(5)){
                disconnected = true;
            }

            if (finished && !disconnected){
                auto socket = client.socket;
                auto query = std::move(client.query);
                bool submitted = workers.submit([socket, query = std::move(query), &store]{
                    try{
                        execute_query(store, socket->fd, query);
                    }
                    catch (const std::exception&){
                        send_result(socket->fd, "Internal error\n");
                    }
                });

                if (!submitted){
                    send_result(socket->fd, "Server busy\n");
                }
            }

            if (finished || disconnected){
                clients.erase(clients.begin() + static_cast<std::ptrdiff_t>(index));
            }
        }

        if (listeners[0].revents & (POLLERR | POLLHUP | POLLNVAL)){
            status = 1;
            break;
        }

        if (listeners[0].revents & POLLIN){
            int socket = accept(main_sock.fd, nullptr, nullptr);

            if (socket == -1){
                if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR){
                    std::perror("Failed to accept connection");
                }

                continue;
            }

            auto client_socket = std::make_shared<Socket>(socket);
            timeval timeout {2, 0};

            if (setsockopt(socket, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout)) == -1){
                continue;
            }

            if (clients.size() >= 1024){
                send_result(socket, "Server busy\n");
                continue;
            }

            clients.push_back({std::move(client_socket), {}});
        }
    }

    return status;
}
