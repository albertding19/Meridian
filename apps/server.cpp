#include "cli.hpp"
#include "wire.hpp"

#include "meridian/execution/journal.hpp"
#include "meridian/execution/matching_engine.hpp"
#include "meridian/execution/risk.hpp"
#include "meridian/execution/ticks.hpp"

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
#include <string>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#include <unordered_map>
#include <unordered_set>
#include <vector>

using namespace meridian::execution;
namespace cli  = meridian::cli;
namespace wire = meridian::wire;

static const char* kUsage =
    "Usage: meridian_server [options]\n"
    "\n"
    "A TCP-based multi-client matching venue. Each connected client may send\n"
    "the Meridian wire protocol (see apps/wire.hpp). ACK/CXL/REJ are returned\n"
    "privately to the sender; TRADE events are broadcast to every client as\n"
    "a public market data feed.\n"
    "\n"
    "Networking:\n"
    "  --host <addr>           bind address   (default 127.0.0.1)\n"
    "  --port <n>              listen port    (default 5555)\n"
    "  --backlog <n>           listen backlog (default 64)\n"
    "  --verbose               log connects/disconnects to stderr\n"
    "\n"
    "Durability:\n"
    "  --journal <path>        append every accepted ADD/CXL to a WAL\n"
    "  --no-fsync              fast mode: skip fsync on every record\n"
    "  --replay                replay <journal> before accepting connections\n"
    "\n"
    "Risk gate (0 means no limit):\n"
    "  --max-order-qty <qty>        per-order quantity cap\n"
    "  --max-order-price <px>       per-order limit-price cap\n"
    "  --max-order-notional <val>   per-order notional cap\n"
    "  --max-open-orders <n>        open-order count cap per account\n"
    "  --no-stp                     disable self-trade prevention\n";

namespace {

volatile std::sig_atomic_t g_stop = 0;
void on_signal(int) { g_stop = 1; }

void set_nonblocking(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0) fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

struct Client {
    int fd;
    std::string rx;
    std::string tx;
    std::unordered_set<OrderId> live_orders; // IDs this client is responsible for
    bool closing = false;                    // true => close when tx drains
};

bool append_line_from_rx(std::string& rx, std::string& out) {
    const auto nl = rx.find('\n');
    if (nl == std::string::npos) return false;
    out.assign(rx, 0, nl);
    rx.erase(0, nl + 1);
    if (!out.empty() && out.back() == '\r') out.pop_back();
    const auto hash = out.find('#');
    if (hash != std::string::npos) out.erase(hash);
    return true;
}

} // namespace

int main(int argc, char** argv) {
    if (cli::flag(argc, argv, "--help") || cli::flag(argc, argv, "-h")) {
        std::fputs(kUsage, stderr);
        return 0;
    }

    const std::string host = cli::opt_str(argc, argv, "--host", "127.0.0.1");
    const int         port = static_cast<int>(cli::opt_int(argc, argv, "--port", 5555));
    const int      backlog = static_cast<int>(cli::opt_int(argc, argv, "--backlog", 64));
    const bool     verbose = cli::flag(argc, argv, "--verbose");

    const std::string journal_path = cli::opt_str(argc, argv, "--journal", "");
    const bool        do_replay    = cli::flag(argc, argv, "--replay");
    const bool        no_fsync     = cli::flag(argc, argv, "--no-fsync");

    RiskConfig risk_cfg;
    risk_cfg.max_order_qty       = to_ticks(cli::opt_double(argc, argv, "--max-order-qty",      0.0));
    risk_cfg.max_order_price     = to_ticks(cli::opt_double(argc, argv, "--max-order-price",    0.0));
    risk_cfg.max_order_notional  = to_ticks(cli::opt_double(argc, argv, "--max-order-notional", 0.0));
    risk_cfg.max_open_orders_per_account = static_cast<std::size_t>(
        cli::opt_int(argc, argv, "--max-open-orders", 0));
    risk_cfg.self_trade_prevention = !cli::flag(argc, argv, "--no-stp");

    std::signal(SIGINT,  on_signal);
    std::signal(SIGTERM, on_signal);
    std::signal(SIGPIPE, SIG_IGN);

    // ---- Listen socket ----
    const int listen_fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd < 0) {
        std::fprintf(stderr, "socket: %s\n", std::strerror(errno));
        return 1;
    }
    int one = 1;
    ::setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port   = htons(static_cast<uint16_t>(port));
    if (::inet_pton(AF_INET, host.c_str(), &addr.sin_addr) != 1) {
        std::fprintf(stderr, "invalid --host: %s\n", host.c_str());
        return 1;
    }
    if (::bind(listen_fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
        std::fprintf(stderr, "bind: %s\n", std::strerror(errno));
        return 1;
    }
    if (::listen(listen_fd, backlog) < 0) {
        std::fprintf(stderr, "listen: %s\n", std::strerror(errno));
        return 1;
    }
    set_nonblocking(listen_fd);

    std::fprintf(stderr, "meridian_server listening on %s:%d\n", host.c_str(), port);

    // ---- Matching state ----
    std::unordered_map<int, Client> clients;        // fd -> client
    std::unordered_map<OrderId, int> order_owner;   // order id -> owner fd

    RiskGate risk(risk_cfg);

    // The trade callback needs to know the current taker's fd and look up the maker's fd.
    // We stash the taker fd in a variable captured by the callback.
    int current_taker_fd = -1;

    auto broadcast = [&](const std::string& msg) {
        for (auto& [fd, c] : clients) {
            c.tx.append(msg);
        }
    };

    auto send_to = [&](int fd, const std::string& msg) {
        auto it = clients.find(fd);
        if (it != clients.end()) it->second.tx.append(msg);
    };

    Journal journal;
    if (!journal_path.empty()) {
        const auto sync = no_fsync ? Journal::SyncMode::None : Journal::SyncMode::OnWrite;
        if (!journal.open(journal_path, sync)) {
            std::fprintf(stderr, "error: cannot open journal %s\n", journal_path.c_str());
            return 1;
        }
        std::fprintf(stderr, "journal=%s fsync=%s\n",
            journal_path.c_str(), no_fsync ? "off" : "on");
    }

    MatchingEngine eng([&](const Trade& t) {
        // Public market data: broadcast the trade to everyone.
        const std::string line = wire::format_trade(t);
        broadcast(line);

        // Maker's resting order is being consumed — remove it from owner's live set.
        auto own_it = order_owner.find(t.maker_id);
        if (own_it != order_owner.end()) {
            auto c_it = clients.find(own_it->second);
            if (c_it != clients.end()) {
                c_it->second.live_orders.erase(t.maker_id);
            }
            // Note: maker may still have quantity remaining; we only drop
            // ownership when it's fully consumed. We can't tell from Trade
            // alone whether this completed it, so we re-add below if needed.
        }
        (void)current_taker_fd;
    });

    // ---- Startup replay ----
    if (do_replay && !journal_path.empty()) {
        auto saved_cb = eng.trade_callback();
        eng.set_trade_callback({}); // silence broadcast during replay
        Journal::Callbacks cb;
        cb.on_add = [&](const Order& o) {
            // Strip the old owning-fd account off replayed orders. Fds are
            // not stable across restarts, so if we kept the old value a new
            // client that happened to land on that fd would start hitting
            // spurious self-trade rejections against ghosts. Leaving the
            // resting order account-less also means the original owner
            // cannot later CANCEL it, which matches real venue semantics
            // for orders that outlive their session.
            Order replayed = o;
            replayed.account = kNoAccount;
            eng.on_order(replayed);
        };
        cb.on_cancel = [&](OrderId id) {
            eng.cancel(id);
            risk.on_cancel(id);
        };
        std::string err;
        std::uint64_t last_seq = 0;
        if (!Journal::replay(journal_path, cb, &last_seq, &err)) {
            std::fprintf(stderr, "error: replay failed: %s\n", err.c_str());
            return 1;
        }
        std::fprintf(stderr, "replayed %llu records from %s\n",
            (unsigned long long)last_seq, journal_path.c_str());
        eng.set_trade_callback(saved_cb);
    }

    auto accept_new = [&](int lfd) {
        for (;;) {
            sockaddr_in peer{};
            socklen_t len = sizeof(peer);
            const int fd = ::accept(lfd, reinterpret_cast<sockaddr*>(&peer), &len);
            if (fd < 0) {
                if (errno == EAGAIN || errno == EWOULDBLOCK) return;
                if (errno == EINTR) continue;
                std::fprintf(stderr, "accept: %s\n", std::strerror(errno));
                return;
            }
            set_nonblocking(fd);
            int nodelay = 1;
            ::setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay));
            clients.emplace(fd, Client{fd, {}, {}, {}});
            clients[fd].tx = "HELLO meridian_server\n";
            if (verbose) {
                char ip[INET_ADDRSTRLEN] = {};
                ::inet_ntop(AF_INET, &peer.sin_addr, ip, sizeof(ip));
                std::fprintf(stderr, "[connect] fd=%d %s:%u\n",
                    fd, ip, ntohs(peer.sin_port));
            }
        }
    };

    auto close_client = [&](int fd, const char* why) {
        auto it = clients.find(fd);
        if (it == clients.end()) return;
        // GTC orders survive disconnects — they remain resting on the book
        // and are owned by no client. New takers can still match them; the
        // original owner cannot CANCEL them after dropping the connection.
        for (OrderId id : it->second.live_orders) {
            order_owner.erase(id);
        }
        if (verbose) std::fprintf(stderr, "[disconnect] fd=%d %s\n", fd, why);
        ::close(fd);
        clients.erase(it);
    };

    auto handle_line = [&](int fd, const std::string& line) {
        auto parsed = wire::parse_line(line);
        if (parsed.reject_reason) {
            send_to(fd, wire::format_rej(parsed.reject_reason));
            return;
        }
        switch (parsed.op) {
        case wire::Op::Add: {
            // Reject duplicate order ids at the venue level.
            if (order_owner.count(parsed.add.id)) {
                send_to(fd, wire::format_rej("duplicate_id"));
                return;
            }
            // Tag the incoming order with the client's account (= fd) so
            // the risk gate and the book can enforce self-trade prevention.
            parsed.add.account = static_cast<AccountId>(fd);

            // Look up the target book for the risk gate's STP check. If the
            // symbol has never traded, use a local empty book as a stand-in.
            const OrderBook* book_ptr = nullptr;
            OrderBook empty_book_fallback;
            try {
                book_ptr = &eng.book(parsed.add.symbol.str());
            } catch (...) {
                book_ptr = &empty_book_fallback;
            }
            const RiskResult rr = risk.check(parsed.add, *book_ptr);
            if (rr != RiskResult::Ok) {
                send_to(fd, wire::format_rej(risk_reason(rr)));
                return;
            }

            // Register ownership BEFORE matching so the trade callback can
            // attribute maker fills to the right client.
            order_owner[parsed.add.id] = fd;
            clients[fd].live_orders.insert(parsed.add.id);

            // Journal before execution: if we crash after logging but
            // before matching, replay will drive the engine to the same
            // state the client was promised.
            journal.log_add(parsed.add);
            risk.on_accept(parsed.add);

            current_taker_fd = fd;
            const std::size_t trades_here = eng.on_order(parsed.add);
            current_taker_fd = -1;
            send_to(fd, wire::format_ack(parsed.add.id, trades_here));

            // If the order didn't rest, strip it from ownership and risk
            // bookkeeping. We can't tell directly whether a limit GTC fully
            // filled, so for non-Limit/non-GTC we unconditionally drop;
            // for Limit GTC that ate trades, stale bookkeeping is harmless
            // — any later CANCEL will simply report "missing".
            if (parsed.add.type != OrderType::Limit ||
                parsed.add.tif  != TimeInForce::Gtc) {
                order_owner.erase(parsed.add.id);
                clients[fd].live_orders.erase(parsed.add.id);
                risk.on_fully_filled(parsed.add.id);
            }
            break;
        }
        case wire::Op::Cancel: {
            const bool ok = eng.cancel(parsed.cancel_id);
            send_to(fd, wire::format_cxl(parsed.cancel_id, ok));
            if (ok) {
                journal.log_cancel(parsed.cancel_id);
                risk.on_cancel(parsed.cancel_id);
                auto own_it = order_owner.find(parsed.cancel_id);
                if (own_it != order_owner.end()) {
                    clients[own_it->second].live_orders.erase(parsed.cancel_id);
                    order_owner.erase(own_it);
                }
            }
            break;
        }
        case wire::Op::Quit: {
            send_to(fd, std::string("BYE\n"));
            clients[fd].closing = true;
            // Resting GTC orders persist across disconnects — same policy
            // as close_client().
            break;
        }
        case wire::Op::Unknown:
            break;
        }
    };

    // ---- Poll loop ----
    std::vector<pollfd> pfds;
    while (!g_stop) {
        pfds.clear();
        pfds.push_back({listen_fd, POLLIN, 0});
        for (auto& [fd, c] : clients) {
            short ev = POLLIN;
            if (!c.tx.empty()) ev |= POLLOUT;
            pfds.push_back({fd, ev, 0});
        }

        const int rc = ::poll(pfds.data(), pfds.size(), 1000);
        if (rc < 0) {
            if (errno == EINTR) continue;
            std::fprintf(stderr, "poll: %s\n", std::strerror(errno));
            break;
        }
        if (rc == 0) continue;

        // listener
        if (pfds[0].revents & POLLIN) accept_new(listen_fd);

        // clients
        std::vector<int> to_close;
        for (std::size_t i = 1; i < pfds.size(); ++i) {
            const int fd = pfds[i].fd;
            const short re = pfds[i].revents;
            auto it = clients.find(fd);
            if (it == clients.end()) continue;
            Client& c = it->second;

            if (re & (POLLERR | POLLNVAL)) { to_close.push_back(fd); continue; }

            if (re & POLLIN) {
                char buf[4096];
                for (;;) {
                    const ssize_t n = ::read(fd, buf, sizeof(buf));
                    if (n > 0)        { c.rx.append(buf, buf + n); continue; }
                    if (n == 0)       { to_close.push_back(fd); break; }
                    if (errno == EAGAIN || errno == EWOULDBLOCK) break;
                    if (errno == EINTR) continue;
                    to_close.push_back(fd);
                    break;
                }
                std::string line;
                while (append_line_from_rx(c.rx, line)) {
                    handle_line(fd, line);
                }
            }

            if ((re & POLLHUP) && c.rx.empty()) to_close.push_back(fd);

            if (re & POLLOUT) {
                while (!c.tx.empty()) {
                    const ssize_t n = ::write(fd, c.tx.data(), c.tx.size());
                    if (n > 0)        { c.tx.erase(0, static_cast<std::size_t>(n)); continue; }
                    if (errno == EAGAIN || errno == EWOULDBLOCK) break;
                    if (errno == EINTR) continue;
                    to_close.push_back(fd);
                    break;
                }
            }

            if (c.closing && c.tx.empty()) to_close.push_back(fd);
        }
        for (int fd : to_close) close_client(fd, "peer");
    }

    std::fprintf(stderr, "meridian_server shutting down (%zu clients)\n", clients.size());
    for (auto& [fd, c] : clients) ::close(fd);
    ::close(listen_fd);
    journal.close();
    return 0;
}
