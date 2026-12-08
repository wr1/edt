#pragma once
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <vector>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <chrono>
#include <time.h>
#include <sys/wait.h>
#include <unistd.h>

namespace treedit {
namespace fs = std::filesystem;
struct Command { int code = -1; std::string output; };
// No shell: paths, spaces and Git revision arguments remain literal argv entries.
inline Command command(const fs::path& cwd, const std::vector<std::string>& args,int timeout_ms=5000) {
    int descriptors[2];
    if (::pipe(descriptors) != 0) return {};
    std::vector<char*> argv;
    for (const auto& arg : args) argv.push_back(const_cast<char*>(arg.c_str()));
    argv.push_back(nullptr);
    auto pid = ::fork();
    if (pid == 0) {
        ::dup2(descriptors[1], STDOUT_FILENO);
        int quiet = ::open("/dev/null", O_WRONLY);
        if (quiet >= 0) { ::dup2(quiet, STDERR_FILENO); ::close(quiet); }
        ::close(descriptors[0]); ::close(descriptors[1]);
        if (::chdir(cwd.c_str()) != 0) _exit(126);
        ::execvp(argv[0], argv.data()); _exit(127);
    }
    ::close(descriptors[1]);
    if (pid < 0) { ::close(descriptors[0]); return {}; }
    Command result; char bytes[16384];
    auto deadline=std::chrono::steady_clock::now()+std::chrono::milliseconds(timeout_ms);
    for (;;) {
        auto left=std::chrono::duration_cast<std::chrono::milliseconds>(deadline-std::chrono::steady_clock::now()).count();
        pollfd ready{descriptors[0],POLLIN,0};
        int available=left>0?::poll(&ready,1,static_cast<int>(left)):0;
        if(available<0&&errno==EINTR)continue;
        if(available<=0){::kill(pid,SIGKILL);::close(descriptors[0]);::waitpid(pid,nullptr,0);return {};}
        auto n = ::read(descriptors[0], bytes, sizeof bytes);
        if (n > 0) {
            if (result.output.size() + n <= 64 * 1024 * 1024) result.output.append(bytes, n);
            else { ::close(descriptors[0]); ::waitpid(pid, nullptr, 0); return {}; }
        } else if (n < 0 && errno == EINTR) continue;
        else break;
    }
    ::close(descriptors[0]); int status = 0;
    while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    result.code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    return result;
}
// Clipboard writers read a private, already-unlinked file as stdin. This avoids
// shell quoting, argv size limits, SIGPIPE, and a long-lived output pipe.
inline bool command_stdin(const std::vector<std::string>&args,std::string_view input,int timeout_ms=600){
    char name[]="/tmp/cpptui-clipboard-XXXXXX";int fd=::mkstemp(name);if(fd<0)return false;::unlink(name);
    while(!input.empty()){auto written=::write(fd,input.data(),input.size());if(written<0&&errno==EINTR)continue;if(written<=0){::close(fd);return false;}input.remove_prefix(written);}
    ::lseek(fd,0,SEEK_SET);std::vector<char*>argv;for(const auto&arg:args)argv.push_back(const_cast<char*>(arg.c_str()));argv.push_back(nullptr);
    auto pid=::fork();if(pid==0){::dup2(fd,STDIN_FILENO);if(fd!=STDIN_FILENO)::close(fd);int quiet=::open("/dev/null",O_WRONLY);if(quiet>=0){::dup2(quiet,STDOUT_FILENO);::dup2(quiet,STDERR_FILENO);::close(quiet);}::execvp(argv[0],argv.data());_exit(127);}
    ::close(fd);if(pid<0)return false;
    auto deadline=std::chrono::steady_clock::now()+std::chrono::milliseconds(timeout_ms);int status=0;
    while(true){auto result=::waitpid(pid,&status,WNOHANG);if(result==pid)return WIFEXITED(status)&&WEXITSTATUS(status)==0;if(result<0&&errno!=EINTR)return false;if(std::chrono::steady_clock::now()>=deadline){::kill(pid,SIGKILL);::waitpid(pid,nullptr,0);return false;}timespec delay{0,5000000};::nanosleep(&delay,nullptr);}
}

inline std::vector<std::string> nul_fields(std::string_view value) {
    std::vector<std::string> fields;
    while (!value.empty()) {
        auto end = value.find('\0');
        fields.emplace_back(value.substr(0, end));
        if (end == value.npos) break;
        value.remove_prefix(end + 1);
    }
    return fields;
}
inline std::string read_file(const fs::path& path) {
    std::error_code ec;
    auto bytes = fs::file_size(path, ec);
    if (ec) throw std::runtime_error("Cannot read " + path.filename().string());
    if (bytes > 16 * 1024 * 1024) throw std::runtime_error("File exceeds the 16 MiB editing limit");
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot open " + path.filename().string());
    std::string value((std::istreambuf_iterator<char>(input)), {});
    if (value.find('\0') != std::string::npos) throw std::runtime_error("Binary file: " + path.filename().string());
    return value;
}
inline bool within(const fs::path& root, const fs::path& path) {
    auto relative = path.lexically_relative(root);
    return !relative.empty() && !relative.is_absolute() && *relative.begin() != "..";
}
// Atomic replacement, preserving permissions. On-disk conflict checks happen before this call.
inline void write_file(const fs::path& path, std::string_view value) {
    fs::create_directories(path.parent_path());
    std::string pattern = (path.parent_path() / ".cpptui-save-XXXXXX").string();
    std::vector<char> name(pattern.begin(), pattern.end()); name.push_back(0);
    int fd = ::mkstemp(name.data());
    if (fd < 0) throw std::runtime_error("Cannot create save file");
    try {
        std::error_code ec;
        auto permissions = fs::status(path, ec).permissions();
        if (!ec) fs::permissions(name.data(), permissions);
        while (!value.empty()) {
            auto n = ::write(fd, value.data(), value.size());
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) throw std::runtime_error("Write failed");
            value.remove_prefix(static_cast<std::size_t>(n));
        }
        if (::fsync(fd) != 0) throw std::runtime_error("Sync failed");
        if (::close(fd) != 0) { fd = -1; throw std::runtime_error("Close failed"); }
        fd = -1;
        fs::rename(name.data(), path);
    } catch (...) {
        if (fd >= 0) ::close(fd);
        std::error_code ec; fs::remove(name.data(), ec); throw;
    }
}
inline std::string trim(std::string value) {
    auto a = value.find_first_not_of(" \t\r\n");
    if (a == value.npos) return {};
    return value.substr(a, value.find_last_not_of(" \t\r\n") - a + 1);
}
} // namespace treedit
