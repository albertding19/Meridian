# Meridian

A C++20 trading engine with three core modules:

- **`meridian_pricing`** — option pricing library
  - Black-Scholes closed-form (price + full Greeks)
  - Cox-Ross-Rubinstein binomial tree (European + American)
  - Monte Carlo simulation with antithetic variates
- **`meridian_backtest`** — event-driven backtester
  - Pluggable `Strategy` interface
  - Portfolio with mark-to-market P&L
  - Performance metrics: Sharpe, max drawdown, return
- **`meridian_execution`** — low-latency execution layer
  - Fixed-point prices/quantities (int64 ticks, 9 decimal places)
  - Lock-free SPSC ring buffer for hot-path order flow
  - Price-time priority limit order book (L2)
  - Matching engine for limit/market orders, GTC/IOC
  - Pre-trade **risk gate**: max order qty / price / notional, per-account
    open-order cap, and self-trade prevention
  - Write-ahead **journal** (text, fsync per record by default) with
    replay-on-startup for crash recovery
  - Non-blocking TCP matching venue (`meridian_server`) with private
    ACK routing and a public TRADE broadcast feed
  - Thin TCP client (`meridian_client`) for driving the venue

## Build

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build
```

## CLI tools

Three real command-line programs are built into `build/`:

### `meridian_price` — option pricer

```bash
./build/meridian_price \
    --type call --spot 100 --strike 100 --maturity 1 \
    --vol 0.25 --rate 0.05 --div 0.02 \
    --method all --greeks
```

Methods: `bs`, `crr`, `mc`, `all`. Pass `--iv <market_px>` to solve implied vol
by Newton-Raphson instead of pricing. Output is one `key value` line per
quantity — trivially parseable from any other tool.

### `meridian_backtest` — CSV-driven backtester

```bash
./build/meridian_sample 750 > data/sample.csv       # optional synthetic gen
./build/meridian_backtest \
    --data data/sample.csv --symbol SAMPLE \
    --cash 100000 --fast 10 --slow 30 --size 100 \
    --slippage-bps 1
```

The CSV is `ts,open,high,low,close[,volume]` with an optional header. Pass
`--data -` to read from stdin. `--print-equity` emits the equity curve and
`--print-fills` the individual fills.

### `meridian_execute` — batch order matcher

```bash
./build/meridian_execute --orders data/sample_orders.txt --stats
```

Input is a line-oriented instruction stream:

```
ADD    <id> <symbol> <BUY|SELL> <LIMIT|MARKET> <GTC|IOC> <price> <qty>
CANCEL <id>
QUIT
```

Trades (`TRADE <maker> <taker> <px> <qty>`) and acks (`ACK`/`CXL`/`REJ`) are
written to stdout in order, with `--stats` printing throughput and
p50/p90/p99 per-order matching latency to stderr at exit.

### `meridian_server` / `meridian_client` — networked matching venue

`meridian_server` is a real TCP matching venue. It's single-threaded and
non-blocking (`poll(2)` over the listen socket and every client connection,
`TCP_NODELAY`, private rx/tx buffers per client), and it uses the exact same
`MatchingEngine` as the batch tool — so everything that works over stdin
works over the network.

```bash
# Terminal 1 — start the venue
./build/meridian_server --host 127.0.0.1 --port 5555 --verbose

# Terminal 2 — pure market-data listener (no input, just prints TRADE lines)
./build/meridian_client --port 5555 --passive

# Terminal 3 — maker posts liquidity, then disconnects. GTC orders persist.
./build/meridian_client --port 5555 --input data/maker_orders.txt

# Terminal 4 — taker sweeps the book; both the taker and the passive
# observer receive the TRADE broadcast in real time.
./build/meridian_client --port 5555 --input data/taker_orders.txt
```

**Protocol.** Clients use the same wire grammar as `meridian_execute`.
On connect the server sends `HELLO meridian_server`; on `QUIT` it replies
`BYE` and closes. `ACK`/`CXL`/`REJ` are routed privately to the originating
client; every `TRADE` is broadcast to all connected clients as a public
market-data feed. GTC orders survive the owning client's disconnect.

`meridian_client` is a thin pipe: stdin → socket, socket → stdout, driven
by `poll(2)`. Pass `--input <file>` to drive it with a script, or
`--passive` to connect without ever writing to the socket.

### Risk + durability

Both `meridian_server` and `meridian_execute` accept the same production
flags:

```
--journal <path>              append every accepted ADD/CXL to a WAL
--replay                      replay <journal> on startup before accepting
--no-fsync                    skip fsync per record (fast, less durable)

--max-order-qty <qty>         per-order quantity cap
--max-order-price <px>        per-order limit-price cap
--max-order-notional <val>    per-order notional (price × qty) cap
--max-open-orders <n>         open-order count cap per account
--no-stp                      disable self-trade prevention (on by default)
```

Rejected orders never reach the book and never get an `ACK` — clients see
`REJ <reason>` with the specific risk code (`max_order_qty`,
`self_trade`, `max_open_orders`, etc.).

The journal is plain text, one record per line, with prices and quantities
stored as raw int64 ticks so the log doubles as an audit trail and replay
is always lossless:

```
1 ADD 1 5 AAPL S L G 101000000000 50000000000 0
2 ADD 2 5 AAPL S L G 101000000000 30000000000 0
...
6 CXL 5
```

On startup with `--replay`, the server reconstructs the book (but not the
trade broadcast — replay uses a silent trade callback) and then begins
accepting new connections against the recovered state. Verified end-to-end
by running a session, `SIGKILL`'ing the server, and having a fresh client
match against the reloaded book.

## Layout

```
include/meridian/   public headers
src/                library implementations
apps/               CLI programs + shared cli.hpp helper
data/               sample generator and example order script
tests/              unit tests
```
