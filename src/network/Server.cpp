//
// Created by david on 11/27/26.
//

#include "Server.h"

#include <cerrno>
#include <csignal>
#include <iostream>
#include <stdexcept>
#include <absl/flags/flag.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include "Connection.h"
#include "commands/ServerCommands.h"
#include "absl/strings/str_cat.h"

Server::Server(uint16_t port, OnDataCallback on_data, OnDataCallback on_master_data, OnTickCallback on_tick, ReplicationState& replication_state)
    : listen_sock_(Socket::create_listener(port)),
      on_data_(std::move(on_data)),
      on_master_data_(std::move(on_master_data)),
      on_tick_(std::move(on_tick)),
      replication_state_(replication_state)
{
    if (!listen_sock_.valid()) {
        throw std::runtime_error("Failed to create listening socket");
    }
    ::signal(SIGPIPE, SIG_IGN); // Prevent crash if a client disconnects mid-write
    poller_.add(listen_sock_.fd(), /*want_read=*/true, /*want_write=*/false);
}

void Server::run() {

    // if the server is a slave, open a connection to the master server upon running
    if (replication_state_.is_replica()) {
        connect_to_master();
        perform_handshake();
        master_conn_->set_nonblocking();
        poller_.add(master_conn_->fd(), /*want_read=*/true, /*want_write=*/false);
        if (on_master_data_) {
            on_master_data_(*master_conn_);
        }
    }

    while (true) {
        auto events = poller_.wait(/*timeout_ms=*/100);

        for (const auto& ev : events) {
            if (ev.fd == listen_sock_.fd()) {
                accept_new_clients();
            } else {
                handle_client_event(ev);
            }
        }

        sweep_closed_connections();

        if (on_tick_) {
            on_tick_();
        }
    }
}

void Server::accept_new_clients() {
    while (true) {
        int client_fd = ::accept(listen_sock_.fd(), nullptr, nullptr);
        if (client_fd < 0) {
            if (errno == EINTR) continue;
            break; // EAGAIN / EWOULDBLOCK: no more pending connections
        }

        Socket client_sock(client_fd);
        client_sock.set_nonblocking();

        auto conn = std::make_unique<Connection>(std::move(client_sock));
        poller_.add(client_fd, /*want_read=*/true, /*want_write=*/false);
        connections_.emplace(client_fd, std::move(conn));
    }
}

void Server::handle_master_event(const PollEvent& ev) {
    Connection& conn = *master_conn_;

    if (ev.error) {
        if (on_close_) {
            on_close_(conn.fd());
        }
        poller_.remove(conn.fd());
        return;
    }

    if (ev.readable) {
        if (!conn.handle_read()) {
            if (on_close_) {
                on_close_(conn.fd());
            }
            poller_.remove(conn.fd());
            return;
        }
        if (on_master_data_) {
            on_master_data_(conn);
        }
    }

    if (ev.writable && !conn.should_close()) {
        if (!conn.handle_write()) {
            if (on_close_) {
                on_close_(conn.fd());
            }
            poller_.remove(conn.fd());
            return;
        }
    }

    // Only subscribe to POLLOUT when we actually have bytes waiting to be sent
    poller_.update(ev.fd, /*want_read=*/true, /*want_write=*/conn.has_pending_writes());
}

void Server::handle_client_event(const PollEvent& ev) {

    if (master_conn_ && ev.fd == master_conn_->fd()) {
        handle_master_event(ev);
        return;
    }

    auto it = connections_.find(ev.fd);
    if (it == connections_.end()) return;
    Connection& conn = *it->second;

    if (ev.error) {
        conn.mark_for_close();
        return;
    }

    if (ev.readable) {
        if (!conn.handle_read()) {
            conn.mark_for_close();
            return;
        }
        if (on_data_) {
            on_data_(conn);
        }
    }

    if (ev.writable && !conn.should_close()) {
        if (!conn.handle_write()) {
            conn.mark_for_close();
            return;
        }
    }

    // Only subscribe to POLLOUT when we actually have bytes waiting to be sent
    poller_.update(ev.fd, /*want_read=*/true, /*want_write=*/conn.has_pending_writes());
}

void Server::sweep_closed_connections() {
    for (auto it = connections_.begin(); it != connections_.end();) {
        if (it->second->should_close()) {
            if (on_close_) {
                on_close_(it->first);
            }
            poller_.remove(it->first);
            it = connections_.erase(it); // ~Connection -> ~Socket -> ::close(fd)
        } else {
            ++it;
        }
    }
}

void Server::connect_to_master() {
    int mfd = ::socket(AF_INET, SOCK_STREAM, 0);

    if (mfd<0) {
        std::cerr << "Error. Could not create socket from replica to master." << std::endl;
        return;
    }

    sockaddr_in addr{};

    if (::inet_pton(AF_INET, replication_state_.master_ip().c_str(), &addr.sin_addr.s_addr) != 1) {
        std::cerr << "Invalid master replication IP address" << std::endl;
        return;
    }

    addr.sin_family = AF_INET;
    addr.sin_port = htons(replication_state_.master_port());

    std::cout << "Trying to connect to " << addr.sin_addr.s_addr << ":" << replication_state_.master_port() << std::endl;
    if (::connect(mfd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr))<0) {
        ::close(mfd);
        std::cout << "error connect socket";
        throw std::runtime_error("Failed to connect to master socket");
    }

    Socket master_socket(mfd);

    master_conn_ = std::make_unique<Connection>(std::move(master_socket));

    std::cout << "Connected to master database, fd: " << mfd << std::endl;
}

// Handshake helper, blocking mode required
static std::string read_crlf_line(Connection& conn) {
    auto& buf = conn.read_buffer();
    while (true) {
        size_t pos = buf.find("\r\n");
        if (pos != std::string::npos) {
            std::string line = buf.substr(0, pos);
            buf.erase(0, pos + 2); // drop line + "\r\n"
            return line;
        }

        char chunk[4096];
        ssize_t n = ::recv(conn.fd(), chunk, sizeof(chunk), 0);
        if (n <= 0) {
            throw std::runtime_error("Master connection failed during handshake");
        }
        buf.append(chunk, static_cast<size_t>(n));
    }
}

std::string read_rdb_snapshot(Connection& conn) {
    std::string header = read_crlf_line(conn); // e.g., "$88"
    if (header.empty() || header[0] != '$') {
        throw std::runtime_error("Expected RDB length header");
    }

    size_t rdb_len = std::stoull(header.substr(1));
    auto& buf = conn.read_buffer();

    while (buf.size() < rdb_len) {
        char chunk[4096];
        ssize_t n = ::recv(conn.fd(), chunk, sizeof(chunk), 0);
        if (n > 0) {
            buf.append(chunk, static_cast<size_t>(n));
        } else if (n == 0) {
            throw std::runtime_error("Master closed connection mid-RDB");
        } else if (errno != EINTR) {
            throw std::runtime_error("Socket error reading RDB");
        }
    }

    std::string rdb = buf.substr(0, rdb_len);
    buf.erase(0, rdb_len);
    return rdb;
}

static void send_all(int fd, std::string_view data) {
    size_t sent = 0;
    while (sent < data.size()) {
        ssize_t n = ::send(fd, data.data() + sent, data.size() - sent, 0);
        if (n > 0) {
            sent += static_cast<size_t>(n);
        } else if (n == 0) {
            throw std::runtime_error("send_all failed: 0 bytes written");
        } else if (errno != EINTR) {
            throw std::runtime_error(
                std::string("send_all failed: ") + std::strerror(errno));
        }
    }
}

void Server::perform_handshake() {
    constexpr auto ping_request = "*1\r\n$4\r\nPING\r\n";

    send_all(master_conn_->fd(), ping_request);

    const auto ping_reply = read_crlf_line(*master_conn_);

    std::cout << ping_reply << std::endl;

    std::ostringstream replconf_port;
    replconf_port << "*3\r\n$8\r\nREPLCONF\r\n$14\r\nlistening-port\r\n";
    replconf_port << Serializer::serializeBulkString(std::to_string(replication_state_.server_port()));

    send_all(master_conn_->fd(), replconf_port.str());

    const auto replfconf_port_resp = read_crlf_line(*master_conn_);

    std::cout << replfconf_port_resp << std::endl;

    send_all(master_conn_->fd(), "*3\r\n$8\r\nREPLCONF\r\n$4\r\ncapa\r\n$6\r\npsync2\r\n");

    const auto replfconf_capa_psync2_resp = read_crlf_line(*master_conn_);

    std::cout << replfconf_capa_psync2_resp << std::endl;

    std::ostringstream psync;
    psync << "*3\r\n$5\r\nPSYNC\r\n$1\r\n?\r\n$2\r\n-1\r\n";
    send_all(master_conn_->fd(),psync.str());

    const auto psync_response = read_crlf_line(*master_conn_);
    std::cout << psync_response << std::endl;

    const auto rdb_response = read_rdb_snapshot(*master_conn_);
    std::cout << rdb_response << std::endl;

}



void Server::send_to_fd(int fd, std::string_view data) {
    const auto it = connections_.find(fd);

    if (it == connections_.end() || it->second->should_close()) {
        return; // connection is already gone
    }

    it->second->queue_response(data);

    // Make sure POLLOUT is armed so the queued bytes get flushed
    poller_.update(fd, /*want_read=*/true, /*want_write=*/it->second->has_pending_writes());
}
