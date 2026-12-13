#include "informes/process.hpp"

#include <thread>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace informes {

namespace {
using Clock = std::chrono::steady_clock;
double since(Clock::time_point t0) {
    return std::chrono::duration<double>(Clock::now() - t0).count();
}
} // namespace

#ifdef _WIN32
namespace {

std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

// Reglas de CommandLineToArgvW: así el hijo recibe exactamente los argumentos dados.
std::wstring quote_arg(const std::wstring& a) {
    if (!a.empty() && a.find_first_of(L" \t\n\v\"") == std::wstring::npos) return a;
    std::wstring r = L"\"";
    std::size_t backslashes = 0;
    for (wchar_t c : a) {
        if (c == L'\\') {
            ++backslashes;
        } else if (c == L'"') {
            r.append(backslashes * 2 + 1, L'\\');
            r += L'"';
            backslashes = 0;
        } else {
            r.append(backslashes, L'\\');
            backslashes = 0;
            r += c;
        }
    }
    r.append(backslashes * 2, L'\\');
    r += L'"';
    return r;
}

struct Handle {
    HANDLE h = nullptr;
    Handle() = default;
    explicit Handle(HANDLE handle) : h(handle) {}
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    ~Handle() { reset(); }
    void reset() {
        if (h && h != INVALID_HANDLE_VALUE) CloseHandle(h);
        h = nullptr;
    }
    bool valid() const { return h && h != INVALID_HANDLE_VALUE; }
};

} // namespace

RunResult run_process(const RunOptions& opt) {
    RunResult res;
    if (opt.argv.empty() || opt.argv[0].empty()) {
        res.error = "no se indicó ningún programa";
        return res;
    }

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE rd = nullptr, wr = nullptr;
    if (!CreatePipe(&rd, &wr, &sa, 0)) {
        res.error = "no se pudo crear la tubería";
        return res;
    }
    Handle pipe_read(rd), pipe_write(wr);
    SetHandleInformation(pipe_read.h, HANDLE_FLAG_INHERIT, 0);

    Handle nul(CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr));

    std::wstring cmd;
    for (const auto& a : opt.argv) {
        if (!cmd.empty()) cmd += L' ';
        cmd += quote_arg(widen(a));
    }
    if (cmd.size() >= 32767) {
        res.error = "la línea de comandos es demasiado larga";
        return res;
    }

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = nul.valid() ? nul.h : nullptr;
    si.hStdOutput = pipe_write.h;
    si.hStdError = pipe_write.h;

    std::wstring wdir = opt.workdir.empty() ? std::wstring() : opt.workdir.wstring();

    // Todo el árbol de procesos vive en un Job: si vence el timeout (o nosotros
    // morimos) el sistema lo mata completo.
    Handle job(CreateJobObjectW(nullptr, nullptr));
    if (job.valid()) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
        info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job.h, JobObjectExtendedLimitInformation, &info, sizeof(info));
    }

    PROCESS_INFORMATION pi{};
    const auto t0 = Clock::now();
    BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE,
                             CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr,
                             wdir.empty() ? nullptr : wdir.c_str(), &si, &pi);
    if (!ok) {
        res.error = "no se pudo iniciar '" + opt.argv[0] + "' (código " + std::to_string(GetLastError()) + ")";
        return res;
    }
    Handle process(pi.hProcess), thread(pi.hThread);
    if (job.valid()) AssignProcessToJobObject(job.h, process.h);
    ResumeThread(thread.h);
    pipe_write.reset();  // el padre ya no escribe: así vemos EOF cuando el hijo termine
    nul.reset();
    res.started = true;

    std::string captured;
    bool truncated = false;
    std::thread reader([&] {
        char buf[4096];
        DWORD got = 0;
        while (ReadFile(pipe_read.h, buf, sizeof(buf), &got, nullptr) && got > 0) {
            std::size_t room = opt.max_output > captured.size() ? opt.max_output - captured.size() : 0;
            std::size_t take = std::min<std::size_t>(room, got);
            captured.append(buf, take);
            if (take < got) truncated = true;
        }
    });

    DWORD wait = WaitForSingleObject(process.h, static_cast<DWORD>(opt.timeout.count()));
    if (wait == WAIT_TIMEOUT) {
        res.timed_out = true;
        if (job.valid()) TerminateJobObject(job.h, 1);
        else TerminateProcess(process.h, 1);
        WaitForSingleObject(process.h, 5000);
    }
    res.wall_seconds = since(t0);
    DWORD code = 0;
    GetExitCodeProcess(process.h, &code);
    res.exit_code = static_cast<int>(code);
    // Si un nieto sigue vivo con la tubería abierta, el Job lo mata al cerrarse.
    job.reset();
    reader.join();
    res.output = std::move(captured);
    res.truncated = truncated;
    return res;
}

#else  // POSIX

RunResult run_process(const RunOptions& opt) {
    RunResult res;
    if (opt.argv.empty() || opt.argv[0].empty()) {
        res.error = "no se indicó ningún programa";
        return res;
    }

    std::vector<char*> args;
    std::vector<std::string> storage = opt.argv;
    for (auto& s : storage) args.push_back(s.data());
    args.push_back(nullptr);
    const std::string workdir = opt.workdir.string();

    int fds[2];
    if (pipe(fds) != 0) {
        res.error = "no se pudo crear la tubería";
        return res;
    }
    fcntl(fds[0], F_SETFD, FD_CLOEXEC);

    const auto t0 = Clock::now();
    pid_t pid = fork();
    if (pid < 0) {
        close(fds[0]);
        close(fds[1]);
        res.error = "fork falló";
        return res;
    }
    if (pid == 0) {
        setpgid(0, 0);  // grupo propio: se puede matar el árbol completo
        int devnull = open("/dev/null", O_RDONLY);
        if (devnull >= 0) { dup2(devnull, 0); close(devnull); }
        dup2(fds[1], 1);
        dup2(fds[1], 2);
        close(fds[1]);
        if (!workdir.empty() && chdir(workdir.c_str()) != 0) _exit(126);
        execvp(args[0], args.data());
        const char msg[] = "no se pudo ejecutar el programa\n";
        if (write(2, msg, sizeof(msg) - 1) < 0) { /* nada que hacer */ }
        _exit(127);
    }
    setpgid(pid, pid);
    close(fds[1]);
    res.started = true;

    const auto deadline = t0 + opt.timeout;
    char buf[4096];
    for (;;) {
        auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now());
        if (left.count() <= 0) {
            res.timed_out = true;
            break;
        }
        pollfd p{fds[0], POLLIN, 0};
        int r = poll(&p, 1, static_cast<int>(std::min<long long>(left.count(), 1000000)));
        if (r < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (r == 0) continue;
        ssize_t got = read(fds[0], buf, sizeof(buf));
        if (got <= 0) break;  // EOF
        std::size_t room = opt.max_output > res.output.size() ? opt.max_output - res.output.size() : 0;
        std::size_t take = std::min<std::size_t>(room, static_cast<std::size_t>(got));
        res.output.append(buf, take);
        if (take < static_cast<std::size_t>(got)) res.truncated = true;
    }
    close(fds[0]);
    if (res.timed_out) kill(-pid, SIGKILL);

    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    res.wall_seconds = since(t0);
    if (WIFEXITED(status)) res.exit_code = WEXITSTATUS(status);
    else if (WIFSIGNALED(status)) res.exit_code = 128 + WTERMSIG(status);
    return res;
}

#endif

} // namespace informes
