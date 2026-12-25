#pragma once
// TCP connection to the FIBS server (plain telnet-style text on port 4321).
// A background thread reads lines and posts `notifyMsg` to `notifyWnd`; the UI
// thread then calls drain() to collect them.
#include <windows.h>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace bg::fibs {

struct NetEvent {
    enum Kind { Connected, Line, Disconnected } kind;
    std::string text;  // line text, or reason for Disconnected
};

class Connection {
public:
    ~Connection();
    void start(const std::string& host, int port, HWND notifyWnd, UINT notifyMsg);
    void send(const std::string& line);  // CRLF is appended
    // Session log: every line received ("<") and sent (">"), with times. Passwords are
    // never written: "login" arguments after the user name and any line sent after a
    // "password" prompt are replaced by ****.
    void setLog(const std::filesystem::path& p);
    void note(const std::string& text) { logLine('*', text); }  // a client event in the log
    size_t logBytes() const { return logBytes_; }  // written to the current log
    void close();
    bool active() const { return running_; }
    // When the TCP connection was made, and when FIBS last sent anything (GetTickCount64; 0: not yet).
    ULONGLONG connectedAt() const { return connectedAt_; }
    ULONGLONG lastReceived() const { return lastRecv_; }
    std::vector<NetEvent> drain();

private:
    void run(std::string host, int port);
    void push(NetEvent e);
    void feed(const char* data, size_t n);

    std::thread thread_;
    std::mutex mu_;
    std::vector<NetEvent> queue_;
    std::atomic<bool> running_{false};
    std::atomic<uintptr_t> sock_{~uintptr_t(0)};
    std::atomic<ULONGLONG> connectedAt_{0}, lastRecv_{0};
    std::atomic<size_t> logBytes_{0};
    HWND wnd_ = nullptr;
    UINT msg_ = 0;
    void logLine(char dir, const std::string& line);
    std::mutex logMu_;
    std::ofstream log_;
    bool lastWasPasswordPrompt_ = false;
    std::string partial_;
    int iacSkip_ = 0;
    bool welcomed_ = false;  // FIBS has accepted the login
};

}  // namespace bg::fibs
