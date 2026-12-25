#pragma once
// The second copy of this program that does the slow engine work (core/engine_task.h). One task at a time.
#include <windows.h>

#include <string>

class EngineHelper {
public:
    EngineHelper() = default;
    EngineHelper(const EngineHelper&) = delete;
    EngineHelper& operator=(const EngineHelper&) = delete;
    ~EngineHelper() { stop(); }
    // Starts on a task. One still being worked on is dropped, with its process.
    bool ask(const std::string& task);
    // Look now and then: true once, when the answer is there.
    bool answer(std::string& out);
    bool busy() const { return busy_; }
    bool running() const { return process_ != nullptr; }
    bool works() const { return failures_ < 3; }  // false: it can't be started here, so do without
    void cancel();
    void stop();

private:
    bool start();
    void fail();
    bool send(const std::string& line);
    HANDLE process_ = nullptr, job_ = nullptr, in_ = nullptr, out_ = nullptr;
    std::string got_;
    bool busy_ = false;
    int failures_ = 0;
    ULONGLONG lastUsed_ = 0;
};

std::string weightsPath();  // the neural net's file beside the program, for fopen
int runEngineProcess();  // what the second copy does, from start to end
