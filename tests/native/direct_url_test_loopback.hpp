#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <functional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <winsock2.h>

namespace direct_url_test {
struct Socket {
    SOCKET value{INVALID_SOCKET};
    explicit Socket(SOCKET s) : value(s) {}
    ~Socket() {
        if (value != INVALID_SOCKET)
            closesocket(value);
    }
    Socket(const Socket &) = delete;
    Socket &operator=(const Socket &) = delete;
};
inline bool writable(SOCKET s, const char *p, size_t size) {
    while (size) {
        const int sent = send(s, p, static_cast<int>(std::min<size_t>(size, 65536)), 0);
        if (sent <= 0)
            return false;
        p += sent;
        size -= static_cast<size_t>(sent);
    }
    return true;
}

class Loopback {
  public:
    using Handler = std::function<void(SOCKET, const std::string &, const std::atomic_bool &)>;
    explicit Loopback(Handler handler) : handler_(std::move(handler)) {
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        int len = sizeof(addr);
        if (listener.value == INVALID_SOCKET ||
            bind(listener.value, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) ||
            listen(listener.value, 4) ||
            getsockname(listener.value, reinterpret_cast<sockaddr *>(&addr), &len))
            throw std::runtime_error("loopback bind");
        port = ntohs(addr.sin_port);
        worker = std::thread([this] { run(); });
    }
    ~Loopback() {
        stopping = true;
        if (worker.joinable())
            worker.join();
    }
    unsigned port{};
    std::wstring url(std::wstring_view route) const {
        return L"http://127.0.0.1:" + std::to_wstring(port) + std::wstring(route);
    }

  private:
    Handler handler_;
    Socket listener{socket(AF_INET, SOCK_STREAM, IPPROTO_TCP)};
    std::atomic_bool stopping{};
    std::thread worker;
    void run() {
        while (!stopping) {
            fd_set sockets;
            FD_ZERO(&sockets);
            FD_SET(listener.value, &sockets);
            timeval timeout{0, 20000};
            if (select(0, &sockets, nullptr, nullptr, &timeout) != 1)
                continue;
            Socket peer(accept(listener.value, nullptr, nullptr));
            if (peer.value == INVALID_SOCKET)
                continue;
            DWORD ms = 1000;
            setsockopt(peer.value, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char *>(&ms), sizeof(ms));
            std::string req;
            std::array<char, 2048> buf{};
            while (req.find("\r\n\r\n") == req.npos && req.size() < 8192) {
                int n = recv(peer.value, buf.data(), static_cast<int>(buf.size()), 0);
                if (n <= 0)
                    break;
                req.append(buf.data(), static_cast<size_t>(n));
            }
            handler_(peer.value, req, stopping);
        }
    }
};
} // namespace direct_url_test
