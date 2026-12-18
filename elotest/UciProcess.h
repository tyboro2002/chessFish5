#pragma once
// Runs an external UCI engine (Stockfish) as a child process and talks to it over pipes.
// Works on Linux/WSL/macOS (fork + pipes) and on Windows (CreateProcess + pipes).
#include <string>
#include <chrono>
#include <stdexcept>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <unistd.h>
#include <signal.h>
#include <poll.h>
#include <sys/wait.h>
#include <cerrno>
#endif

class UciProcess {
public:
    explicit UciProcess(const std::string &path) { start(path); }
    ~UciProcess() { stop(); }
    UciProcess(const UciProcess &) = delete;
    UciProcess &operator=(const UciProcess &) = delete;

    void send(const std::string &line) {
        std::string s = line + "\n";
        writeAll(s.data(), s.size());
    }

    // Read one line (without the newline). Returns false on timeout or if the process ended.
    bool readLine(std::string &out, int timeoutMs) {
        auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
        while (true) {
            size_t nl = buffer_.find('\n');
            if (nl != std::string::npos) {
                out = buffer_.substr(0, nl);
                if (!out.empty() && out.back() == '\r') out.pop_back();
                buffer_.erase(0, nl + 1);
                return true;
            }
            int left = (int)std::chrono::duration_cast<std::chrono::milliseconds>(
                           deadline - std::chrono::steady_clock::now()).count();
            if (left <= 0) return false;
            if (!readSome(left)) return false;
        }
    }

    // Read lines until one starts with `prefix`; returns that line, or "" on timeout.
    std::string waitFor(const std::string &prefix, int timeoutMs) {
        auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
        std::string line;
        while (true) {
            int left = (int)std::chrono::duration_cast<std::chrono::milliseconds>(
                           deadline - std::chrono::steady_clock::now()).count();
            if (left <= 0 || !readLine(line, left)) return "";
            if (line.rfind(prefix, 0) == 0) return line;
        }
    }

private:
    std::string buffer_;

#ifdef _WIN32
    HANDLE inWrite_ = nullptr, outRead_ = nullptr;
    PROCESS_INFORMATION pi_{};

    void start(const std::string &path) {
        SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
        HANDLE inRead, outWrite;
        if (!CreatePipe(&inRead, &inWrite_, &sa, 0) || !CreatePipe(&outRead_, &outWrite, &sa, 0))
            throw std::runtime_error("CreatePipe failed");
        SetHandleInformation(inWrite_, HANDLE_FLAG_INHERIT, 0);
        SetHandleInformation(outRead_, HANDLE_FLAG_INHERIT, 0);
        STARTUPINFOA si{};
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdInput = inRead;
        si.hStdOutput = outWrite;
        si.hStdError = outWrite;
        std::string cmd = "\"" + path + "\"";
        if (!CreateProcessA(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi_))
            throw std::runtime_error("could not start " + path);
        CloseHandle(inRead);
        CloseHandle(outWrite);
    }
    void writeAll(const char *p, size_t n) {
        DWORD w;
        while (n) {
            if (!WriteFile(inWrite_, p, (DWORD)n, &w, nullptr)) throw std::runtime_error("engine pipe closed");
            p += w; n -= w;
        }
    }
    bool readSome(int timeoutMs) {
        auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
        while (true) {
            DWORD avail = 0;
            if (!PeekNamedPipe(outRead_, nullptr, 0, nullptr, &avail, nullptr)) return false;
            if (avail) {
                char tmp[4096];
                DWORD got = 0;
                if (!ReadFile(outRead_, tmp, avail < sizeof(tmp) ? avail : (DWORD)sizeof(tmp), &got, nullptr) || !got) return false;
                buffer_.append(tmp, got);
                return true;
            }
            if (std::chrono::steady_clock::now() >= deadline) return false;
            Sleep(1);
        }
    }
    void stop() {
        if (!pi_.hProcess) return;
        try { send("quit"); } catch (...) {}
        if (WaitForSingleObject(pi_.hProcess, 2000) != WAIT_OBJECT_0) TerminateProcess(pi_.hProcess, 0);
        CloseHandle(pi_.hProcess); CloseHandle(pi_.hThread);
        CloseHandle(inWrite_); CloseHandle(outRead_);
        pi_.hProcess = nullptr;
    }
#else
    int inFd_ = -1, outFd_ = -1;
    pid_t pid_ = -1;

    void start(const std::string &path) {
        signal(SIGPIPE, SIG_IGN); // a crashed engine must not kill the test
        int in[2], out[2];
        if (pipe(in) || pipe(out)) throw std::runtime_error("pipe failed");
        pid_ = fork();
        if (pid_ < 0) throw std::runtime_error("fork failed");
        if (pid_ == 0) {
            dup2(in[0], 0); dup2(out[1], 1); dup2(out[1], 2);
            close(in[0]); close(in[1]); close(out[0]); close(out[1]);
            execl(path.c_str(), path.c_str(), (char *)nullptr);
            _exit(127);
        }
        close(in[0]); close(out[1]);
        inFd_ = in[1]; outFd_ = out[0];
    }
    void writeAll(const char *p, size_t n) {
        while (n) {
            ssize_t w = write(inFd_, p, n);
            if (w < 0) { if (errno == EINTR) continue; throw std::runtime_error("engine pipe closed"); }
            p += w; n -= (size_t)w;
        }
    }
    bool readSome(int timeoutMs) {
        pollfd pfd{outFd_, POLLIN, 0};
        int r = poll(&pfd, 1, timeoutMs);
        if (r <= 0) return false;
        char tmp[4096];
        ssize_t got = read(outFd_, tmp, sizeof(tmp));
        if (got <= 0) return false;
        buffer_.append(tmp, (size_t)got);
        return true;
    }
    void stop() {
        if (pid_ <= 0) return;
        try { send("quit"); } catch (...) {}
        for (int i = 0; i < 200; ++i) { if (waitpid(pid_, nullptr, WNOHANG) == pid_) { pid_ = -1; break; } usleep(10000); }
        if (pid_ > 0) { kill(pid_, SIGKILL); waitpid(pid_, nullptr, 0); }
        close(inFd_); close(outFd_);
        pid_ = -1;
    }
#endif
};
