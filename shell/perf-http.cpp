#include "perf-http.h"

#include <cstdio>

#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
#define PT_HAS_HTTP 1
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <cerrno>
#include <thread>
#endif

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

namespace ptshell {

#ifdef PT_HAS_HTTP
namespace {

constexpr int kTimeoutMs = 10000;

// http://host[:port]/path, host possibly in [brackets].
bool split_url(const std::string& url, std::string& host, std::string& port, std::string& path,
               std::string& authority) {
    const std::string scheme = "http://";
    if (url.compare(0, scheme.size(), scheme) != 0) return false;
    const size_t slash = url.find('/', scheme.size());
    authority = url.substr(scheme.size(), slash == std::string::npos ? std::string::npos : slash - scheme.size());
    path      = slash == std::string::npos ? "/" : url.substr(slash);
    port      = "80";
    const size_t colon = authority.rfind(':');
    host = authority;
    if (colon != std::string::npos && authority.find(']', colon) == std::string::npos) {
        host = authority.substr(0, colon);
        port = authority.substr(colon + 1);
    }
    if (host.size() > 1 && host.front() == '[' && host.back() == ']') host = host.substr(1, host.size() - 2);
    return !host.empty() && !port.empty() && authority.find('@') == std::string::npos;
}

int connect_to(const std::string& host, const std::string& port) {
    addrinfo hints{};
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* list = nullptr;
    if (getaddrinfo(host.c_str(), port.c_str(), &hints, &list) != 0) return -1;
    int fd = -1;
    for (addrinfo* a = list; a && fd < 0; a = a->ai_next) {
        fd = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if (fd < 0) continue;
        // Non-blocking only to connect, so a dead address costs the timeout and no more.
        const int flags = fcntl(fd, F_GETFL, 0);
        fcntl(fd, F_SETFL, flags | O_NONBLOCK);
        bool ok = connect(fd, a->ai_addr, a->ai_addrlen) == 0;
        if (!ok && errno == EINPROGRESS) {
            pollfd    p{fd, POLLOUT, 0};
            int       err = 0;
            socklen_t len = sizeof(err);
            ok = poll(&p, 1, kTimeoutMs) == 1 && getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) == 0 && err == 0;
        }
        if (!ok) {
            close(fd);
            fd = -1;
            continue;
        }
        fcntl(fd, F_SETFL, flags);
    }
    freeaddrinfo(list);
    return fd;
}

bool http_post(const std::string& url, const std::string& body) {
    std::string host, port, path, authority;
    if (!split_url(url, host, port, path, authority)) return false;
    const int fd = connect_to(host, port);
    if (fd < 0) return false;
    const timeval tv{kTimeoutMs / 1000, 0};
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
#ifdef SO_NOSIGPIPE
    const int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
    const std::string request = "POST " + path + " HTTP/1.1\r\nHost: " + authority +
                                "\r\nUser-Agent: TranceTracker\r\nContent-Type: text/plain\r\nContent-Length: " +
                                std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
    bool ok = true;
    for (size_t at = 0; ok && at < request.size();) {
        const ssize_t n = send(fd, request.data() + at, request.size() - at, MSG_NOSIGNAL);
        ok = n > 0;
        if (ok) at += static_cast<size_t>(n);
    }
    // The status line is all that is read.
    std::string answer;
    char        buf[256];
    while (ok && answer.find('\n') == std::string::npos && answer.size() < sizeof(buf)) {
        const ssize_t n = recv(fd, buf, sizeof(buf), 0);
        if (n <= 0) break;
        answer.append(buf, static_cast<size_t>(n));
    }
    close(fd);
    const size_t space = answer.find(' ');
    return ok && answer.compare(0, 5, "HTTP/") == 0 && space != std::string::npos && space + 1 < answer.size() &&
           answer[space + 1] == '2';
}

}  // namespace
#endif

bool HttpPerfSender::available() {
#ifdef PT_HAS_HTTP
    return true;
#else
    return false;
#endif
}

void HttpPerfSender::post(const std::string& url, const std::string& body) {
    state_ = std::make_shared<std::atomic<int>>(-1);
#ifdef PT_HAS_HTTP
    state_->store(0);
    std::thread([state = state_, url, body] { state->store(http_post(url, body) ? 1 : -1); }).detach();
#else
    (void)url;
    (void)body;
#endif
}

std::string device_model() {
    for (const char* path : {"/proc/device-tree/model", "/sys/devices/virtual/dmi/id/product_name"}) {
        std::FILE* f = std::fopen(path, "rb");
        if (!f) continue;
        char         buf[64];
        const size_t n = std::fread(buf, 1, sizeof(buf), f);
        std::fclose(f);
        std::string model(buf, n);
        model = model.substr(0, model.find_first_of(std::string("\n\0", 2)));
        if (!model.empty()) return model;
    }
    return {};
}

}  // namespace ptshell
