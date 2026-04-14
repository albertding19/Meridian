#include "cli.hpp"

#include <arpa/inet.h>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

#include <string>

namespace cli = meridian::cli;

static const char* kUsage =
    "Usage: meridian_client --host <addr> --port <n> [--input <file>] [--passive]\n"
    "\n"
    "Opens a TCP connection to a meridian_server and pipes lines between\n"
    "stdin (or --input) and the socket. Server output is written to stdout.\n"
    "\n"
    "Options:\n"
    "  --host <addr>   server address   (default 127.0.0.1)\n"
    "  --port <n>      server port      (default 5555)\n"
    "  --input <file>  read commands from file instead of stdin\n"
    "  --passive       do not read any input; just stream server output\n"
    "                  until the connection closes (useful as a market\n"
    "                  data listener)\n";

namespace {

volatile std::sig_atomic_t g_stop = 0;
void on_signal(int) { g_stop = 1; }

void set_nonblocking(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0) fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

} // namespace

int main(int argc, char** argv) {
    if (cli::flag(argc, argv, "--help") || cli::flag(argc, argv, "-h")) {
        std::fputs(kUsage, stderr);
        return 0;
    }

    const std::string host = cli::opt_str(argc, argv, "--host", "127.0.0.1");
    const int         port = static_cast<int>(cli::opt_int(argc, argv, "--port", 5555));
    const std::string input_path = cli::opt_str(argc, argv, "--input", "-");
    const bool        passive = cli::flag(argc, argv, "--passive");

    std::signal(SIGINT,  on_signal);
    std::signal(SIGTERM, on_signal);
    std::signal(SIGPIPE, SIG_IGN);

    // Open input source.
    int in_fd = -1;
    if (!passive) {
        in_fd = STDIN_FILENO;
        if (input_path != "-") {
            in_fd = ::open(input_path.c_str(), O_RDONLY);
            if (in_fd < 0) {
                std::fprintf(stderr, "open %s: %s\n", input_path.c_str(), std::strerror(errno));
                return 1;
            }
        }
    }

    // Connect.
    const int sock = ::socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) {
        std::fprintf(stderr, "socket: %s\n", std::strerror(errno));
        return 1;
    }
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port   = htons(static_cast<uint16_t>(port));
    if (::inet_pton(AF_INET, host.c_str(), &addr.sin_addr) != 1) {
        std::fprintf(stderr, "invalid --host: %s\n", host.c_str());
        return 1;
    }
    if (::connect(sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
        std::fprintf(stderr, "connect %s:%d: %s\n", host.c_str(), port, std::strerror(errno));
        return 1;
    }
    int nodelay = 1;
    ::setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay));
    set_nonblocking(sock);
    if (in_fd >= 0) set_nonblocking(in_fd);

    std::string stdin_buf;
    std::string sock_tx;
    bool stdin_eof = passive; // passive mode starts with "no input to send"

    while (!g_stop) {
        pollfd pfds[2];
        pfds[0] = {sock,  POLLIN, 0};
        if (!sock_tx.empty()) pfds[0].events |= POLLOUT;
        pfds[1] = {in_fd, static_cast<short>(stdin_eof ? 0 : POLLIN), 0};

        const int nfds = stdin_eof ? 1 : 2;
        const int rc = ::poll(pfds, nfds, 1000);
        if (rc < 0) {
            if (errno == EINTR) continue;
            std::fprintf(stderr, "poll: %s\n", std::strerror(errno));
            break;
        }

        // Socket -> stdout
        if (pfds[0].revents & POLLIN) {
            char buf[4096];
            for (;;) {
                const ssize_t n = ::read(sock, buf, sizeof(buf));
                if (n > 0)        { ::fwrite(buf, 1, static_cast<std::size_t>(n), stdout); std::fflush(stdout); continue; }
                if (n == 0)       { g_stop = 1; break; }
                if (errno == EAGAIN || errno == EWOULDBLOCK) break;
                if (errno == EINTR) continue;
                g_stop = 1; break;
            }
        }

        // Stdin -> socket buffer
        if (!stdin_eof && (pfds[1].revents & POLLIN)) {
            char buf[4096];
            for (;;) {
                const ssize_t n = ::read(in_fd, buf, sizeof(buf));
                if (n > 0)        { sock_tx.append(buf, buf + n); continue; }
                if (n == 0)       {
                    stdin_eof = true;
                    if (!passive) sock_tx.append("QUIT\n");
                    break;
                }
                if (errno == EAGAIN || errno == EWOULDBLOCK) break;
                if (errno == EINTR) continue;
                stdin_eof = true; break;
            }
        }

        // Drain sock_tx
        if (pfds[0].revents & POLLOUT) {
            while (!sock_tx.empty()) {
                const ssize_t n = ::write(sock, sock_tx.data(), sock_tx.size());
                if (n > 0)        { sock_tx.erase(0, static_cast<std::size_t>(n)); continue; }
                if (errno == EAGAIN || errno == EWOULDBLOCK) break;
                if (errno == EINTR) continue;
                g_stop = 1; break;
            }
        }

        if (pfds[0].revents & (POLLHUP | POLLERR | POLLNVAL)) g_stop = 1;
    }

    if (in_fd != STDIN_FILENO && in_fd >= 0) ::close(in_fd);
    ::close(sock);
    return 0;
}
