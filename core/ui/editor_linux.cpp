// Editor on Linux. GTK cannot be loaded into every DAW, so the WebView runs in a process of its
// own (helper_linux.cpp). The helper is built into the plugin, and the two talk over a socket:
//
//   helper -> plugin   "call <id> <op> <index> <value> <text>"   "file <id> <path>"
//                      "window <X11 id of the helper's window>"
//   plugin -> helper   "reply <id> <length> <type>" + bytes (length -1: not found)
//                      "show"   "hide"
#include "editor.h"

#include <chrono>
#include <condition_variable>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <locale>
#include <mutex>
#include <spawn.h>
#include <sstream>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

#include "ui_helper.h" // generated: the helper program, ui_helper[]

extern char** environ;

namespace hafen::ui {
namespace {

bool sendAll(int fd, const void* data, std::size_t size)
{
    for (auto* at = static_cast<const char*>(data); size > 0;) {
        const auto n = fd == -1 ? -1 : ::send(fd, at, size, MSG_NOSIGNAL);
        if (n <= 0)
            return false;
        at += n;
        size -= static_cast<std::size_t>(n);
    }
    return true;
}

class Remote final : public Editor {
public:
    explicit Remote(Callbacks callbacks)
        : callbacks_(std::move(callbacks))
    {
    }

    ~Remote() override
    {
        if (socket_ != -1)
            ::shutdown(socket_, SHUT_RDWR); // the helper quits, and serve() returns
        if (thread_.joinable())
            thread_.join();
        if (child_ > 0) {
            for (int i = 0; i < 100 && ::waitpid(child_, nullptr, WNOHANG) == 0; ++i)
                ::usleep(10000);
            if (::waitpid(child_, nullptr, WNOHANG) == 0) {
                ::kill(child_, SIGKILL);
                ::waitpid(child_, nullptr, 0);
            }
        }
        if (socket_ != -1)
            ::close(socket_);
    }

    bool setParent(void* window, int width, int height) override
    {
        if (socket_ != -1)
            return false;
        int ends[2];
        if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, ends))
            return false;
        const bool started = start(ends[1], reinterpret_cast<std::uintptr_t>(window), width, height);
        ::close(ends[1]);
        if (!started) {
            ::close(ends[0]);
            return false;
        }
        socket_ = ends[0];
        thread_ = std::thread([this] { serve(); });
        return true;
    }

    void setVisible(bool visible) override { send(visible ? "show\n" : "hide\n", {}); }

    std::uintptr_t window() override
    {
        std::unique_lock<std::mutex> lock(windowing_);
        windowKnown_.wait_for(lock, std::chrono::seconds(5), [this] { return window_ != 0; });
        return window_;
    }

private:
    bool start(int socket, std::uintptr_t parent, int width, int height)
    {
        const int program = ::memfd_create("hafen-ui", MFD_CLOEXEC);
        if (program == -1)
            return false;
        bool ok = true;
        for (std::size_t done = 0; ok && done < sizeof ui_helper;) {
            const auto n = ::write(program, ui_helper + done, sizeof ui_helper - done);
            ok = n > 0;
            done += ok ? static_cast<std::size_t>(n) : 0;
        }

        std::vector<std::string> args { "hafen-ui", std::to_string(parent), std::to_string(width), std::to_string(height) };
        std::vector<std::string> env { "GDK_BACKEND=x11" }; // the parent is an X11 window
        for (char** e = environ; *e; ++e)
            if (std::strncmp(*e, "GDK_BACKEND=", 12))
                env.emplace_back(*e);
        const auto pointers = [](std::vector<std::string>& strings) {
            std::vector<char*> out;
            for (auto& s : strings)
                out.push_back(s.data());
            out.push_back(nullptr);
            return out;
        };
        auto argv = pointers(args), envp = pointers(env);

        posix_spawn_file_actions_t actions;
        posix_spawn_file_actions_init(&actions);
        posix_spawn_file_actions_adddup2(&actions, socket, 3);
        const auto path = "/proc/self/fd/" + std::to_string(program);
        ok = ok && !::posix_spawn(&child_, path.c_str(), &actions, nullptr, argv.data(), envp.data());
        posix_spawn_file_actions_destroy(&actions);
        ::close(program);
        if (!ok)
            std::fprintf(stderr, "hafen: cannot start the UI process\n");
        return ok;
    }

    void send(const std::string& line, const std::string& bytes)
    {
        const std::lock_guard<std::mutex> lock(writing_);
        if (sendAll(socket_, line.data(), line.size()))
            sendAll(socket_, bytes.data(), bytes.size());
    }

    void serve()
    {
        std::string buffer;
        char chunk[4096];
        for (;;) {
            const auto n = ::read(socket_, chunk, sizeof chunk);
            if (n <= 0)
                return;
            const auto seen = buffer.size(); // a line can be megabytes of sound code: search only what is new
            buffer.append(chunk, static_cast<std::size_t>(n));
            for (auto end = buffer.find('\n', seen); end != std::string::npos; end = buffer.find('\n')) {
                answer(buffer.substr(0, end));
                buffer.erase(0, end + 1);
            }
        }
    }

    void answer(const std::string& line)
    {
        std::istringstream in(line);
        in.imbue(std::locale::classic());
        std::string kind, id;
        in >> kind >> id;
        std::optional<File> found;
        if (kind == "call") {
            std::string op;
            int index = 0;
            double value = 0;
            in >> op >> index >> value;
            std::string text; // the rest of the line, after one space
            if (in.get() == ' ')
                std::getline(in, text);
            found = File { callbacks_.call(op, index, value, text), "application/json" };
        } else if (kind == "file") {
            std::string path;
            std::getline(in >> std::ws, path);
            found = callbacks_.file(path);
        } else if (kind == "window") {
            const std::lock_guard<std::mutex> lock(windowing_);
            window_ = static_cast<std::uintptr_t>(std::strtoull(id.c_str(), nullptr, 10));
            windowKnown_.notify_all();
            return;
        } else {
            return;
        }
        if (found)
            send("reply " + id + " " + std::to_string(found->data.size()) + " " + found->type + "\n", found->data);
        else
            send("reply " + id + " -1 none\n", {});
    }

    Callbacks callbacks_;
    std::mutex writing_, windowing_;
    std::condition_variable windowKnown_;
    std::uintptr_t window_ = 0;
    std::thread thread_;
    pid_t child_ = -1;
    int socket_ = -1;
};

} // namespace

std::unique_ptr<Editor> Editor::create(Callbacks callbacks)
{
    return std::make_unique<Remote>(std::move(callbacks));
}

} // namespace hafen::ui
