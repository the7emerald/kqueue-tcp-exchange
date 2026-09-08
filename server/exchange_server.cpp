#include <iostream>
#include <string>
#include <cstring>
#include <vector>
#include <queue>
#include <sstream>
#include <algorithm>
#include <unordered_map>
#include <unordered_set>

#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <cstdlib>
#include <cerrno>
#include <poll.h>

enum class ClientRole {
    UNKNOWN,
    TRADER,
    MARKET_DATA,
};

enum class ClientCommand {
    LOGIN,
    BUY,
    SELL,
    CANCEL,
    SUBSCRIBE,
    UNSUBSCRIBE,
    QUIT,
    UNRECOGNIZED,
};

enum class ServerReply {
    OK,
    ERROR,
    ORDER_ACCEPTED,
    ORDER_CANCELLED,
    BOUGHT,
    SOLD,
    TRADE,
};

ClientCommand parse_command(const std::string& word) {
    if (word == "LOGIN") return ClientCommand::LOGIN;
    if (word == "BUY") return ClientCommand::BUY;
    if (word == "SELL") return ClientCommand::SELL;
    if (word == "CANCEL") return ClientCommand::CANCEL;
    if (word == "SUBSCRIBE") return ClientCommand::SUBSCRIBE;
    if (word == "UNSUBSCRIBE") return ClientCommand::UNSUBSCRIBE;
    if (word == "QUIT") return ClientCommand::QUIT;
    return ClientCommand::UNRECOGNIZED;
}

std::string to_string(ServerReply reply) {
    switch (reply) {
        case ServerReply::OK: return "OK";
        case ServerReply::ERROR: return "ERROR";
        case ServerReply::ORDER_ACCEPTED: return "ORDER_ACCEPTED";
        case ServerReply::ORDER_CANCELLED: return "ORDER_CANCELLED";
        case ServerReply::BOUGHT: return "BOUGHT";
        case ServerReply::SOLD: return "SOLD";
        case ServerReply::TRADE: return "TRADE";
    }
    return "ERROR";
}

struct ClientState {
    ClientRole role = ClientRole::UNKNOWN;
    std::string username; 
};


void send_reply(int client_fd, ServerReply reply, const std::string& detail = "") {
    std::string line = to_string(reply);
    if (!detail.empty()) {
        line += " " + detail;
    }
    line += "\n";
    send(client_fd, line.c_str(), line.size(), 0);
}

bool handle_message(
    int client_id,
    int client_fd,
    const std::string& message,
    std::unordered_map<int, ClientState>& client_id_to_state,
    std::unordered_map<std::string, int>& username_to_client_id,
    std::unordered_map<std::string, std::unordered_set<int>>& ticker_to_subscribers
) {
    std::cout << "[client " << client_id << "] " << message << std::endl;

    std::istringstream iss(message);
    std::string command_word;
    iss >> command_word;

    ClientCommand command = parse_command(command_word);
    ClientState& state = client_id_to_state[client_id];

    if (state.role == ClientRole::UNKNOWN) {
        if (command == ClientCommand::LOGIN) {
            std::string username;
            iss >> username;
            if (username.empty()) {
                send_reply(client_fd, ServerReply::ERROR, "LOGIN requires a username");
                return false;
            }

            if (username_to_client_id.count(username) > 0) {
                send_reply(client_fd, ServerReply::ERROR, "username already in use");
                return false;
            }
            state.role = ClientRole::TRADER;
            state.username = username;
            username_to_client_id[username] = client_id;

            std::cout << "Client " << client_id << " logged in as Trader \""
                      << username << "\"" << std::endl;
            send_reply(client_fd, ServerReply::OK, "logged in as " + username);
            return false;
        }

        if (command == ClientCommand::SUBSCRIBE) {
            std::string ticker;
            iss >> ticker;
            if (ticker.empty()) {
                send_reply(client_fd, ServerReply::ERROR, "SUBSCRIBE requires a ticker");
                return false;
            }
            state.role = ClientRole::MARKET_DATA;
            ticker_to_subscribers[ticker].insert(client_id);
            std::cout << "Client " << client_id
                      << " is now a Market-Data client, subscribed to "
                      << ticker << std::endl;
            send_reply(client_fd, ServerReply::OK, "subscribed to " + ticker);
            return false;
        }
        send_reply(client_fd, ServerReply::ERROR, "must LOGIN or SUBSCRIBE first");
        return false;
    }

    if (state.role == ClientRole::TRADER) {
        switch (command) {
            case ClientCommand::BUY:
            case ClientCommand::SELL:
            case ClientCommand::CANCEL:
                send_reply(client_fd, ServerReply::OK);
                break;
            case ClientCommand::QUIT:
                send_reply(client_fd, ServerReply::OK, "byeeee");
                return true;
            default:
                send_reply(client_fd, ServerReply::ERROR, "invalid trader command");
                break;
        }
        return false;
    }

    if (state.role == ClientRole::MARKET_DATA) {
        switch (command) {
            case ClientCommand::SUBSCRIBE: {
                std::string ticker;
                iss >> ticker;
                if (ticker.empty()) {
                    send_reply(client_fd, ServerReply::ERROR, "SUBSCRIBE requires a ticker");
                    break;
                }
                ticker_to_subscribers[ticker].insert(client_id);
                send_reply(client_fd, ServerReply::OK, "subscribed to " + ticker);
                break;
            }
            case ClientCommand::UNSUBSCRIBE: {
                std::string ticker;
                iss >> ticker;
                if (ticker.empty()) {
                    send_reply(client_fd, ServerReply::ERROR, "UNSUBSCRIBE requires a ticker");
                    break;
                }
                ticker_to_subscribers[ticker].erase(client_id);
                send_reply(client_fd, ServerReply::OK, "unsubscribed from " + ticker);
                break;
            }
            case ClientCommand::QUIT:
                send_reply(client_fd, ServerReply::OK, "byeeee");
                return true;
            default:
                send_reply(client_fd, ServerReply::ERROR, "invalid market-data command");
                break;
        }
        return false;
    }

    return false;
}

const char* DEFAULT_HOST = "127.0.0.1";
const int DEFAULT_PORT = 5000;
const int MAX_CLIENTS = 10;

int main(int argc, char* argv[]) {

    //take in args
    if (argc > 3) {
        std::cerr << "Usage: " << argv[0] << " [host] [port]\n";
        return 1;
    }

    const char* host = DEFAULT_HOST;
    int port = DEFAULT_PORT;

    if (argc >= 2) {
        host = argv[1];
    } else {
        std::cout << "No host given, using default host " << DEFAULT_HOST << "\n";
    }

    if (argc >= 3) {
        port = std::atoi(argv[2]);
    } else {
        std::cout << "No port given, using default port " << DEFAULT_PORT << "\n";
    }

    //create socket
    int server_fd = socket(AF_INET, SOCK_STREAM, 0);

    if (server_fd < 0) {
        perror("socket");
        return 1;
    }
    std::cout << "Socket created"<<std::endl;
    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in server_addr{};
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(port);

    //bind to host and port
    if (std::strcmp(host, "0.0.0.0") == 0) {
        server_addr.sin_addr.s_addr = htonl(INADDR_ANY);
    } else if (inet_pton(AF_INET, host, &server_addr.sin_addr) <= 0) {
        perror("inet_pton");
        close(server_fd);
        return 1;
    }
    if (bind(server_fd,
             reinterpret_cast<struct sockaddr*>(&server_addr),
             sizeof(server_addr)) < 0) {
        perror("bind");
        close(server_fd);
        return 1;
    }
    std::cout << "Bind successful\n";

    //listen
    if (listen(server_fd, MAX_CLIENTS) < 0) {
        perror("listen");
        close(server_fd);
        return 1;
    }

    std::cout << "Server listening on " << host << ":" << port << std::endl;

    //listen to all clients using poll
    std::vector<pollfd> poll_fds;
    poll_fds.push_back({server_fd, POLLIN, 0});

    //maps
    std::unordered_map<int, int> fd_to_client_id;
    std::unordered_map<int, int> client_id_to_fd;
    std::unordered_map<int, std::string> client_id_to_buffer;

    std::unordered_map<int, ClientState> client_id_to_state;
    std::unordered_map<std::string, int> username_to_client_id;
    std::unordered_map<std::string, std::unordered_set<int>> ticker_to_subscribers;

    int next_client_id = 1;

    while (true) {
        int ready = poll(poll_fds.data(), poll_fds.size(), -1);
        if (ready < 0) {
            perror("poll");
            break;
        }

        for (size_t i = 0; i < poll_fds.size(); ++i) {
            if (!(poll_fds[i].revents & POLLIN)) {
                continue;
            }

            //new client
            if (poll_fds[i].fd == server_fd) {
                struct sockaddr_in client_addr{};
                socklen_t client_len = sizeof(client_addr);

                int client_fd = accept(
                    server_fd,
                    reinterpret_cast<struct sockaddr*>(&client_addr),
                    &client_len
                );

                if (client_fd < 0) {
                    if (errno != ECONNABORTED && errno != EINTR) {
                        perror("accept");
                    }
                    continue;
                }

                int client_id = next_client_id++;
                fd_to_client_id[client_fd] = client_id;
                client_id_to_fd[client_id] = client_fd;
                client_id_to_state[client_id] = ClientState{};

                std::cout << "Client " << client_id << " connected (fd "
                          << client_fd << ")\n";
                poll_fds.push_back({client_fd, POLLIN, 0});
                continue;
            }

            //existing client
            int client_fd = poll_fds[i].fd;
            int client_id = fd_to_client_id[client_fd];
            char buffer[1024];
            ssize_t bytes = recv(client_fd, buffer, sizeof(buffer) - 1, 0);

            if (bytes <= 0) {
                if (bytes < 0) {
                    perror("recv");
                }
                std::cout << "Client " << client_id << " disconnected (fd "
                          << client_fd << ")\n";

                const ClientState& state = client_id_to_state[client_id];
                if (state.role == ClientRole::TRADER) {
                    username_to_client_id.erase(state.username);
                }
                for (auto& pair : ticker_to_subscribers) {
                    pair.second.erase(client_id);
                }
                client_id_to_state.erase(client_id);

                shutdown(client_fd, SHUT_RDWR);
                close(client_fd);
                fd_to_client_id.erase(client_fd);
                client_id_to_fd.erase(client_id);
                poll_fds.erase(poll_fds.begin() + i);
                i--;
                continue;
            }

            client_id_to_buffer[client_id] += std::string(buffer, bytes);
        }

        //process buffer
        std::vector<int> disconnected_clients;
        std::vector<int> quitting_clients;
        for (auto& pair : client_id_to_buffer) {
            const int client_id = pair.first;
            std::string& buffer = pair.second;
            while (!buffer.empty()) {
                //find msg
                size_t msg_end = buffer.find('\n');
                if (msg_end == std::string::npos) {
                    break;
                }
                std::string message = buffer.substr(0, msg_end);
                buffer.erase(0, msg_end + 1);

                bool wants_to_quit = handle_message(
                    client_id,
                    client_id_to_fd[client_id],
                    message,
                    client_id_to_state,
                    username_to_client_id,
                    ticker_to_subscribers
                );

                if (wants_to_quit) {
                    quitting_clients.push_back(client_id);
                    break;  // ignore anything still buffered after QUIT
                }
            }
            if(client_id_to_fd.find(client_id) == client_id_to_fd.end()) {
                //incomeplete buffer -- discard
                std::cout<<"Discarding incomplete buffer for client "<<client_id<<": "<<buffer<<std::endl;
                buffer.clear();
                disconnected_clients.push_back(client_id);
            }
        }
        for(auto client_id : disconnected_clients) {
            client_id_to_buffer.erase(client_id);
        }

        // Close out any client that just sent QUIT.
        for (int client_id : quitting_clients) {
            auto fd_it = client_id_to_fd.find(client_id);
            if (fd_it == client_id_to_fd.end()) {
                continue;  // already gone (e.g. also hung up on us)
            }
            int client_fd = fd_it->second;

            std::cout << "Client " << client_id << " quit (fd "
                      << client_fd << ")\n";

            const ClientState& state = client_id_to_state[client_id];
            if (state.role == ClientRole::TRADER) {
                username_to_client_id.erase(state.username);
            }
            for (auto& ticker_pair : ticker_to_subscribers) {
                ticker_pair.second.erase(client_id);
            }
            client_id_to_state.erase(client_id);
            client_id_to_buffer.erase(client_id);

            shutdown(client_fd, SHUT_RDWR);
            close(client_fd);
            fd_to_client_id.erase(client_fd);
            client_id_to_fd.erase(client_id);

            poll_fds.erase(
                std::remove_if(
                    poll_fds.begin(),
                    poll_fds.end(),
                    [client_fd](const pollfd& pfd) { return pfd.fd == client_fd; }
                ),
                poll_fds.end()
            );
        }
    }

    //close everything
    std::cout<< "Shutting down server"<<std::endl;
    for (const pollfd& pfd : poll_fds) {
        close(pfd.fd);
    }

    return 0;
}