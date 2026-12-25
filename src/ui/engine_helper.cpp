#include "ui/engine_helper.h"

#include <algorithm>
#include <memory>
#include <thread>
#include <vector>

#include "core/engine_task.h"
#include "core/gnubg_engine.h"

// (fopen takes the process's code page: UTF-8 by the manifest, or the PC's own on an old Windows)
std::string weightsPath() {
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring dir(exe);
    dir = dir.substr(0, dir.find_last_of(L"\\/") + 1);
    dir += L"nngnubg.weights";
    std::string path(size_t(WideCharToMultiByte(CP_ACP, 0, dir.c_str(), int(dir.size()), nullptr, 0, nullptr, nullptr)), '\0');
    WideCharToMultiByte(CP_ACP, 0, dir.c_str(), int(dir.size()), path.data(), int(path.size()), nullptr, nullptr);
    return path;
}

bool EngineHelper::start() {
    if (process_ && WaitForSingleObject(process_, 0) == WAIT_TIMEOUT) return true;
    stop();
    // (not GetModuleFileName: after an update has renamed the running program, that names the new one)
    wchar_t exe[MAX_PATH * 2];
    DWORD n = MAX_PATH * 2;
    if (!QueryFullProcessImageNameW(GetCurrentProcess(), 0, exe, &n)) return false;
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    HANDLE theirIn = nullptr, theirOut = nullptr;
    if (!CreatePipe(&theirIn, &in_, &sa, 0)) return false;
    if (!CreatePipe(&out_, &theirOut, &sa, 0)) {
        CloseHandle(theirIn);
        stop();
        return false;
    }
    SetHandleInformation(in_, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(out_, HANDLE_FLAG_INHERIT, 0);
    // only these two handles go along: not, say, the connection to FIBS
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    std::vector<char> list(size);
    STARTUPINFOEXW si{};
    si.StartupInfo.cb = sizeof si;
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdInput = theirIn;
    si.StartupInfo.hStdOutput = theirOut;
    si.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(list.data());
    HANDLE pass[] = {theirIn, theirOut};
    PROCESS_INFORMATION pi{};
    std::wstring command = L"\"" + std::wstring(exe) + L"\" --engine";
    BOOL ok = InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &size);
    if (ok) {
        ok = UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, pass, sizeof pass, nullptr, nullptr) &&
             CreateProcessW(exe, command.data(), nullptr, nullptr, TRUE, CREATE_SUSPENDED | CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS | EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr,
                            &si.StartupInfo, &pi);
        DeleteProcThreadAttributeList(si.lpAttributeList);
    }
    CloseHandle(theirIn);
    CloseHandle(theirOut);
    if (!ok) { stop(); return false; }
    process_ = pi.hProcess;
    job_ = CreateJobObjectW(nullptr, nullptr);  // it ends with us, whatever happens to us
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
    limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (job_ && SetInformationJobObject(job_, JobObjectExtendedLimitInformation, &limit, sizeof limit)) AssignProcessToJobObject(job_, process_);
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    return true;
}

void EngineHelper::stop() {
    if (process_) TerminateProcess(process_, 0);
    for (HANDLE* h : {&in_, &out_, &process_, &job_}) {
        if (*h) CloseHandle(*h);
        *h = nullptr;
    }
    got_.clear();
    busy_ = false;
}

void EngineHelper::cancel() {
    if (busy_) stop();
}

bool EngineHelper::send(const std::string& task) {
    const std::string line = task + "\n";
    DWORD done = 0;
    return WriteFile(in_, line.data(), DWORD(line.size()), &done, nullptr) && done == line.size();
}

void EngineHelper::fail() {
    stop();
    ++failures_;
}

bool EngineHelper::ask(const std::string& task) {
    if (!works()) return false;
    cancel();
    const bool running = process_ && WaitForSingleObject(process_, 0) == WAIT_TIMEOUT;
    if (!running) got_.clear();
    if (!start() || !send(task)) {
        fail();
        return false;
    }
    busy_ = true;
    lastUsed_ = GetTickCount64();
    return true;
}

bool EngineHelper::answer(std::string& out) {
    if (!busy_) {
        if (process_ && GetTickCount64() - lastUsed_ > 300000) stop();  // unused for five minutes
        return false;
    }
    DWORD waiting = 0;
    if (!PeekNamedPipe(out_, nullptr, 0, nullptr, &waiting, nullptr)) { fail(); return false; }
    if (waiting) {
        std::string part(waiting, '\0');
        DWORD n = 0;
        if (!ReadFile(out_, part.data(), waiting, &n, nullptr)) { fail(); return false; }
        got_.append(part, 0, n);
    }
    const size_t end = got_.find('\n');
    if (end == std::string::npos) return false;
    out = got_.substr(0, end);
    got_.erase(0, end + 1);
    busy_ = false;
    lastUsed_ = GetTickCount64();
    if (out == "error") { fail(); return false; }
    failures_ = 0;
    return true;
}

int runEngineProcess() {
    if (!bg::gnubg::init(weightsPath())) return 1;
    const HANDLE in = GetStdHandle(STD_INPUT_HANDLE), out = GetStdHandle(STD_OUTPUT_HANDLE);
    std::string got;
    char part[4096];
    for (DWORD n = 0; ReadFile(in, part, sizeof part, &n, nullptr) && n;) {
        got.append(part, n);
        for (size_t end; (end = got.find('\n')) != std::string::npos; got.erase(0, end + 1)) {
            const std::string line = bg::task::run(got.substr(0, end)) + "\n";
            DWORD done = 0;
            if (!WriteFile(out, line.data(), DWORD(line.size()), &done, nullptr)) return 0;
        }
    }
    return 0;
}
