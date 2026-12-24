// The UI process of editor_linux.cpp, which describes the protocol: the WebView, inside the
// DAW's window. It ends when the plugin closes the socket (file descriptor 3).
#include "editor.h"

#include <cstdint>
#include <cstdlib>
#include <glib-unix.h>
#include <gtk/gtk.h>
#include <locale>
#include <sstream>
#include <sys/socket.h>
#include <unistd.h>

namespace {

constexpr int plugin = 3;
std::string buffer;
std::unique_ptr<hafen::ui::Editor> editor;

void receive()
{
    char chunk[4096];
    const auto n = ::read(plugin, chunk, sizeof chunk);
    if (n <= 0)
        std::_Exit(0);
    buffer.append(chunk, static_cast<std::size_t>(n));
}

bool takeLine(std::string& line)
{
    const auto end = buffer.find('\n');
    if (end == std::string::npos)
        return false;
    line = buffer.substr(0, end);
    buffer.erase(0, end + 1);
    return true;
}

void command(const std::string& line)
{
    if (editor && (line == "show" || line == "hide"))
        editor->setVisible(line == "show");
}

// Sends a request and waits for its reply.
std::optional<hafen::ui::File> request(const std::string& kind, const std::string& rest)
{
    static unsigned requests = 0;
    const auto id = std::to_string(++requests);
    const auto out = kind + " " + id + " " + rest + "\n";
    if (::send(plugin, out.data(), out.size(), MSG_NOSIGNAL) != static_cast<ssize_t>(out.size()))
        std::_Exit(0);
    for (;;) {
        std::string line;
        while (!takeLine(line))
            receive();
        std::istringstream in(line);
        std::string word, replyId, type;
        long long length = -1;
        in >> word;
        if (word != "reply") {
            command(line);
            continue;
        }
        in >> replyId >> length >> type;
        if (length < 0)
            return {};
        while (buffer.size() < static_cast<std::size_t>(length))
            receive();
        hafen::ui::File file { buffer.substr(0, static_cast<std::size_t>(length)), type };
        buffer.erase(0, static_cast<std::size_t>(length));
        return file;
    }
}

gboolean onInput(gint, GIOCondition, gpointer)
{
    receive();
    for (std::string line; takeLine(line);)
        command(line);
    return G_SOURCE_CONTINUE;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc != 4 || !gtk_init_check(&argc, &argv))
        return 1;

    hafen::ui::Callbacks callbacks;
    callbacks.file = [](const std::string& path) { return request("file", path); };
    callbacks.call = [](const std::string& op, int index, double value, const std::string& text) {
        std::ostringstream line; // gtk_init set the user's locale; numbers go over in the C locale
        line.imbue(std::locale::classic());
        line << (op.empty() ? "state" : op) << ' ' << index << ' ' << value << ' ';
        for (const char c : text)
            line << (c == '\n' || c == '\r' ? ' ' : c); // a request is one line
        const auto reply = request("call", line.str());
        return reply ? reply->data : std::string("{}");
    };
    editor = hafen::ui::Editor::create(std::move(callbacks));
    if (!editor)
        return 1;
    editor->setParent(reinterpret_cast<void*>(static_cast<std::uintptr_t>(std::strtoull(argv[1], nullptr, 10))),
                      std::atoi(argv[2]), std::atoi(argv[3]));
    const auto own = "window " + std::to_string(editor->window()) + "\n";
    if (::send(plugin, own.data(), own.size(), MSG_NOSIGNAL) != static_cast<ssize_t>(own.size()))
        return 1;
    g_unix_fd_add(plugin, static_cast<GIOCondition>(G_IO_IN | G_IO_HUP), onInput, nullptr);
    gtk_main();
    return 0;
}
