#include <winsock2.h>
#include <ws2tcpip.h>
#include <mstcpip.h>

#include "net/fibs_conn.h"

#pragma comment(lib, "ws2_32.lib")

namespace bg::fibs {

Connection::~Connection() { close(); }

void Connection::start(const std::string& host, int port, HWND wnd, UINT msg) {
    close();
    {   // what the connection before this one left behind (its "disconnected" above all) isn't ours
        std::lock_guard<std::mutex> lk(mu_);
        queue_.clear();
    }
    connectedAt_ = lastRecv_ = 0;
    wnd_ = wnd;
    msg_ = msg;
    partial_.clear();
    iacSkip_ = 0;
    welcomed_ = false;
    running_ = true;
    thread_ = std::thread(&Connection::run, this, host, port);
}

void Connection::setLog(const std::filesystem::path& p) {
    std::lock_guard<std::mutex> lk(logMu_);
    if (log_.is_open()) log_.close();
    log_.open(p, std::ios::app);
    logBytes_ = 0;
}

void Connection::logLine(char dir, const std::string& line) {
    std::lock_guard<std::mutex> lk(logMu_);
    std::string text = line;
    if (dir == '<') {
        std::string low = line;
        for (char& c : low) c = char(tolower((unsigned char)c));
        lastWasPasswordPrompt_ = low.find("password") != std::string::npos;
    } else {
        if (lastWasPasswordPrompt_) text = "****";
        else if (text.rfind("login ", 0) == 0) {
            // login <client> <clip version> <user> <password>
            size_t pos = 0;
            for (int i = 0; i < 4 && pos != std::string::npos; ++i) pos = text.find(' ', pos + 1);
            if (pos != std::string::npos) text = text.substr(0, pos) + " ****";
        }
        lastWasPasswordPrompt_ = false;
    }
    if (!log_.is_open()) return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    char stamp[32];
    snprintf(stamp, sizeof stamp, "%02d:%02d:%02d.%03d %c ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, dir);
    log_ << stamp << text << '\n';
    logBytes_ += text.size() + 16;
    log_.flush();
}

void Connection::push(NetEvent e) {
    if (e.kind == NetEvent::Line) logLine('<', e.text);
    else logLine('*', e.kind == NetEvent::Connected ? std::string("connected") : "disconnected: " + e.text);
    {
        std::lock_guard<std::mutex> lk(mu_);
        queue_.push_back(std::move(e));
    }
    PostMessageW(wnd_, msg_, 0, 0);
}

std::vector<NetEvent> Connection::drain() {
    std::lock_guard<std::mutex> lk(mu_);
    std::vector<NetEvent> out;
    out.swap(queue_);
    return out;
}

// Split the byte stream into lines; strip telnet negotiation (IAC) sequences.
void Connection::feed(const char* data, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        unsigned char c = static_cast<unsigned char>(data[i]);
        if (iacSkip_ > 0) {
            // IAC WILL/WONT/DO/DONT take one option byte after the command byte
            if (iacSkip_ == 2 && (c < 251 || c > 254)) iacSkip_ = 1;
            --iacSkip_;
            continue;
        }
        if (c == 255) { iacSkip_ = 2; continue; }
        if (c == '\r' || c == 7) continue;  // CR and bell
        if (c == '\n') {
            if (partial_.rfind("1 ", 0) == 0) welcomed_ = true;
            push({NetEvent::Line, partial_});
            partial_.clear();
            continue;
        }
        partial_ += char(c);
        if (partial_.size() >= 16384) {  // no line of FIBS is this long
            push({NetEvent::Line, partial_});
            partial_.clear();
        }
    }
    // Prompts ("login: ", "password: ", "> ") arrive without a newline.
    if (partial_.size() >= 2 && partial_.size() < 40 && partial_.back() == ' ' &&
        (partial_[partial_.size() - 2] == ':' || partial_[partial_.size() - 2] == '>') &&
        (!welcomed_ || partial_ == "> " || partial_.find("assword") != std::string::npos)) {  // (not the first half of what somebody says)
        push({NetEvent::Line, partial_});
        partial_.clear();
    }
}

// connect() with a limit (Windows alone waits about 21 s per address), given up at once when
// `running` goes false, so closing never holds up the window. The socket is blocking afterwards.
static bool connectWithin(SOCKET s, const ADDRINFOEXW* a, int ms, const std::atomic<bool>& running) {
    u_long nonBlocking = 1;
    ioctlsocket(s, FIONBIO, &nonBlocking);
    bool ok = connect(s, a->ai_addr, int(a->ai_addrlen)) == 0;
    if (!ok && WSAGetLastError() == WSAEWOULDBLOCK) {
        for (int waited = 0; waited < ms && running && !ok; waited += 200) {
            fd_set w, e;
            FD_ZERO(&w);
            FD_ZERO(&e);
            FD_SET(s, &w);
            FD_SET(s, &e);
            timeval tv{0, 200000};
            int n = select(0, nullptr, &w, &e, &tv);
            if (n < 0 || (n > 0 && FD_ISSET(s, &e))) break;
            ok = n > 0 && FD_ISSET(s, &w);
        }
    }
    nonBlocking = 0;
    ioctlsocket(s, FIONBIO, &nonBlocking);
    return ok;
}

// getaddrinfo that can be given up: a slow name server must not hold up the window when it closes the connection.
static ADDRINFOEXW* lookUp(const std::string& host, int port, const std::atomic<bool>& running) {
    ADDRINFOEXW hints{}, *res = nullptr;
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    OVERLAPPED wait{};
    wait.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!wait.hEvent) return nullptr;
    HANDLE cancel = nullptr;
    const std::wstring name(host.begin(), host.end());
    int e = GetAddrInfoExW(name.c_str(), std::to_wstring(port).c_str(), NS_DNS, nullptr, &hints, &res, nullptr, &wait, nullptr, &cancel);
    if (e == WSA_IO_PENDING) {
        while (WaitForSingleObject(wait.hEvent, 100) == WAIT_TIMEOUT)
            if (!running && cancel) {
                GetAddrInfoExCancel(&cancel);
                cancel = nullptr;  // (it still signals the event)
            }
        e = GetAddrInfoExOverlappedResult(&wait);
    }
    CloseHandle(wait.hEvent);
    if (e == NO_ERROR) return res;
    if (res) FreeAddrInfoExW(res);
    return nullptr;
}

void Connection::run(std::string host, int port) {
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        running_ = false;
        push({NetEvent::Disconnected, "Winsock failed to start"});
        return;
    }
    std::string reason = "Connection closed by server";
    ADDRINFOEXW* res = lookUp(host, port, running_);
    if (!res) {
        reason = "Could not look up " + host;
    } else {
        SOCKET s = INVALID_SOCKET;
        for (ADDRINFOEXW* a = res; a && s == INVALID_SOCKET; a = a->ai_next) {
            s = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
            if (s == INVALID_SOCKET) continue;
            if (!running_ || !connectWithin(s, a, 15000, running_)) { closesocket(s); s = INVALID_SOCKET; }
        }
        FreeAddrInfoExW(res);
        if (s == INVALID_SOCKET) {
            reason = "Could not connect to " + host + ":" + std::to_string(port);
        } else {
            sock_ = uintptr_t(s);
            if (!running_) { closesocket(s); sock_ = ~uintptr_t(0); }
            else {
                // keepalives: a dead connection is noticed and routers don't forget an idle one
                tcp_keepalive ka{1, 60000, 5000};
                DWORD got = 0;
                WSAIoctl(s, SIO_KEEPALIVE_VALS, &ka, sizeof ka, nullptr, 0, &got, nullptr, nullptr);
                DWORD sendMs = 5000;  // send() runs on the window's thread: never wait long
                setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&sendMs), sizeof sendMs);
                connectedAt_ = lastRecv_ = GetTickCount64();
                push({NetEvent::Connected, ""});
                char buf[4096];
                for (;;) {
                    int n = recv(s, buf, sizeof buf, 0);
                    if (n <= 0) break;
                    lastRecv_ = GetTickCount64();
                    feed(buf, size_t(n));
                }
                if (!partial_.empty()) push({NetEvent::Line, partial_});
                if (!running_) reason = "Disconnected";
                uintptr_t expected = uintptr_t(s);
                if (sock_.compare_exchange_strong(expected, ~uintptr_t(0))) closesocket(s);
            }
        }
    }
    running_ = false;
    push({NetEvent::Disconnected, reason});
    WSACleanup();
}

void Connection::send(const std::string& line) {
    uintptr_t s = sock_;
    if (s == ~uintptr_t(0)) return;
    logLine('>', line);
    std::string data = line + "\r\n";
    const char* p = data.data();
    int left = int(data.size());
    while (left > 0) {
        int n = ::send(SOCKET(s), p, left, 0);
        if (n <= 0) {  // half a line may be gone: this connection is no good any more, and the reader notices at once
            shutdown(SOCKET(s), SD_BOTH);
            break;
        }
        p += n;
        left -= n;
    }
}

void Connection::close() {
    running_ = false;
    uintptr_t s = sock_.exchange(~uintptr_t(0));
    if (s != ~uintptr_t(0)) {
        shutdown(SOCKET(s), SD_BOTH);
        closesocket(SOCKET(s));
    }
    if (thread_.joinable()) thread_.join();
}

}  // namespace bg::fibs
