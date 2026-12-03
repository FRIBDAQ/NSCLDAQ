# NSCLDAQ perftools

Tools for performance testing and basic diagnostics on individual pieces of
NSCLDAQ (pipes, sockets, ring buffers, the event builder's inputs, file output).

> **Not built by a normal NSCLDAQ build.** Enable with `--enable-perftools`
> (autotools) or `-DENABLE_PERFTOOLS=ON` (cmake). Installed, they land in
> `$DAQBIN/perftools`, separate from the normal NSCLDAQ programs.

Source `daqsetup.bash` for the NSCLDAQ version under test first (it sets
`DAQBIN`, `DAQTCLLIBS`, …), then run `$DAQBIN/perftools/<tool>`. Every tool
except `metertest` takes GNU-style long options (`--name=value`) and supports
`--help` (options + defaults) and `--version`; `meterserver.tcl` takes a
positional port.

**Units.** Sizes given in MB/KB on the command line are binary (`--mbytes`,
`--ring-mbytes` = MiB; `--buffersize` = KiB) except `ringsend --rate`, which is
10⁶ bytes/s. The summary block's `MB/s` is MiB/s (2²⁰); the harness reports GB/s
= 10⁹ bytes/s.

Sweeps of these tools are driven by the Python harness in
`/aaron/dev/nscldaq_perftests` (`pipeperf.py`, `sockperf_local.py`,
`sockperf_remote.py`, `bufferedoutput.py`, `rdoperf.py`, `fragsrcperf.py`,
`evbperf.py` (event builder: Orderer | glom timed by `pipeperf`), plus
`run_all.py`, `summarize.py`, `make_plots.py`, and `stacksample.py` (gdb
stack sampling of a live process, per named thread, when `perf` is not
allowed)); the testing methodology and how
to read results live in `PERFORMANCE_FINDINGS.md` there.

## Tools at a glance

| tool | kind | summary |
|------|------|---------|
| [`pipeperf`](#pipeperf--unix-pipe-throughput-meter-pipe) | measure | throughput of a Unix pipe |
| [`sockperf`](#sockperf--tcp-socket-throughput-meter-socket) | measure | throughput of a TCP socket |
| [`rdoperf`](#rdoperf--ring-buffer-input-rate-meter-the-ring-name) | measure | rate of data arriving into a ring buffer |
| [`fragsrcperf`](#fragsrcperf--ring-fragment-source-throughput-meter-ringfragsrc) | measure | throughput of a ring fragment source (poses as an event builder) |
| [`bufferedoutperf`](#bufferedoutperf--buffered-file-write-throughput-no-meter) | measure | throughput of `io::CBufferedOutput` to a file |
| [`pipesend`](#pipesend--byte-stream-to-stdout-feeds-pipeperf) | generator | byte stream to stdout (feeds `pipeperf`) |
| [`socksend`](#socksend--byte-stream-over-tcp-feeds-sockperf) | generator | byte stream over TCP (feeds `sockperf`) |
| [`ritemsource`](#ritemsource--ring-item-stream-to-stdout) | generator | stream of `PHYSICS_EVENT` ring items (to stdout) |
| [`ringsend`](#ringsend--ring-items-into-a-ring-buffer-feeds-rdoperf) | generator | `PHYSICS_EVENT` ring items straight into a ring (feeds `rdoperf`) |
| [`runmaker`](#runmaker--a-complete-run-to-stdout) | generator | a complete run: begin / data / end |
| [`fragmaker`](#fragmaker--event-builder-fragments-to-stdout-for-glom) | generator | event-builder fragments (to test glom) |
| [`checkevfiles`](#checkevfiles--physics_event-timestamp-check) | checker | checks `PHYSICS_EVENT` timestamps increment by one |
| [`evbfilecheck`](#evbfilecheck--event-builder-output-check) | checker | checks event-builder output correctness |
| [`metertest`](#metertest--meter-server-smoke-test) | test | meter-server smoke test |

## Output: logs and the meter

The four metered tools (`pipeperf`, `sockperf`, `rdoperf`, `fragsrcperf`) report
two independent ways; `bufferedoutperf` writes the same log but has no meter.

- **`--logfile=PATH` is the measurement.** The tool appends a summary block
  (below) to the file. **Without `--logfile` nothing is recorded** — use it for
  every real run.
- **`--meter-host=HOST` is a live view, not data** (the four metered tools
  only). The tool pushes instantaneous bytes/sec to a meter server;
  `meterserver.tcl` draws a needle gauge per meter. It shows a moving needle
  only — no statistics, nothing recorded. Start the server first for a metered
  run; a tool exits if it cannot reach the server.

Pass both to watch the needle while the log captures the results.

### The meter server

```
$DAQBIN/perftools/meterserver.tcl 2000        # listen port
```

Starts **empty**; a gauge appears when a tool registers its meter (empty = up
and waiting, not broken). It prints `Connected to client ...` as tools attach,
and finds `meter.tcl` beside itself, so it runs from any directory. It needs a
display (`$DISPLAY`) and the Tcl packages `Tk`, `snit`, and NSCLDAQ's
`bindDown` (installed under `$DAQTCLLIBS/widgets`). Nothing adds `$DAQTCLLIBS`
to the Tcl path, so if it reports `can't find package bindDown`, run it as
`TCLLIBPATH=$DAQTCLLIBS $DAQBIN/perftools/meterserver.tcl 2000`.

### The summary block

The headline is the **aggregate** (total bytes ÷ total measured time) — the
single per-run (per-trial) datum, printed at high precision so a repeat harness
can difference aggregates across runs for a mean ± CI without being
quantization-limited. The per-pass mean, min/max, and standard deviation
(sample, n-1, with its CV) are single-run context only — pass-to-pass variation
within one run (one sample per pass, each pass many reads), not run-to-run
variation. Stdev needs ≥ 2 samples, so with `--nsamples=1` it reads `n/a`. The
value in parentheses is in MiB/s. Illustrative (sockperf defaults, 1000 passes of
8 MiB):

```
==== sockperf summary 2026-11-05 10:51:00 ====
  samples          : 1000
  wall elapsed (s) : 2.203
  total bytes      : 8388608000
  aggregate        : 3.810000e+09 bytes/sec (3633.50 MiB/s)
  per-pass mean    : 3.812e+09 bytes/sec
  per-pass min/max : 3.500e+09 / 3.950e+09 bytes/sec
  per-pass stdev   : 6.100e+07 bytes/sec (1.60 % CV)
```

### Shared options (the four metered tools)

| option | meaning | default |
|--------|---------|---------|
| `--nsamples=N` | measurement passes, then summarize and exit | `1000` |
| `--logfile=PATH` | append the summary here (nothing recorded without it) | — |
| `--meter-host=HOST` | meter server host (omit → no GUI) | *(none)* |
| `--meter-port=PORT` | meter server port | `2000` |
| `--verbose` | print each pass (stderr; rdoperf: stdout) | *off* |

`--bufsize` and the *what-to-measure* options are per-tool; see each below.

## Measuring tools

### `pipeperf` — Unix pipe throughput (meter `pipe`)

Reads `--blocksize` bytes from stdin per pass and times it; if the sender closes
the pipe early it stops and summarizes the samples so far.

Options: `--blocksize=BYTES` (4 MiB) per pass; `--warmup=N` (0) passes are read
untimed before the clock starts, so a feeding pipeline's start-up stays out of
the summary; `--bufsize=BYTES` (4 MiB) is the
request per `read()` (a read returns at most what is in the pipe, ≤ the pipe
capacity). The request relative to the pipe capacity sets the regime: smaller
than the capacity leaves data in the pipe so writer and reader overlap; equal or
larger empties it on every read, forcing lock-step (slower — the defaults, 4 MiB
vs a 64 KiB pipe, are in this regime). `--pipe-size=BYTES` sets the stdin pipe
capacity via `F_SETPIPE_SZ` (rounded up to a power of two; above
`/proc/sys/fs/pipe-max-size` an unprivileged call fails and pipeperf exits).

```
$DAQBIN/perftools/pipesend | $DAQBIN/perftools/pipeperf --logfile=pipe.log
```

### `sockperf` — TCP socket throughput (meter `socket`)

Listens on `--port`, accepts one connection from the sender (`socksend`), and
times reads. **Two-process** — start the receiver, then the sender. If the
sender closes the connection mid-run it summarizes what it got (a reset or other
read error exits 1 with no summary). The listener sets `SO_REUSEADDR`, so
back-to-back runs can reuse the same `--port` while the previous connection is
in `TIME_WAIT`.

Options: `--port=PORT` *(required)*; `--blocksize=BYTES` (8 MiB);
`--bufsize=BYTES` (8 MiB) caps each `read()`; `--rcvbuf=BYTES` sets `SO_RCVBUF`
on the listener before `listen()` (the accepted socket inherits it). Setting it
**disables TCP receive-buffer autotuning** and is capped at
`net.core.rmem_max`, so it is usually slower than the default unless that cap is
raised first.

```
$DAQBIN/perftools/sockperf --port=9000 --logfile=sock.log   # receiver
$DAQBIN/perftools/socksend --host=localhost --port=9000     # sender, another shell
```

### `rdoperf` — ring buffer input rate (meter: the ring name)

Attaches to an existing ring as a consumer and takes `--nsamples` samples: empty
the ring (`skip`, no copy-out), sleep `--interval-ms`, then count the bytes that
arrived; rate = bytes / timed window (the window includes the `skip` and any
sleep overshoot, so it is ≥ the interval). It measures the producer's fill rate,
not a copying consumer. (Requires a realtime-clock resolution finer than
interval/10.)

Options: `--ring=NAME` *(required)*; `--interval-ms=MS` (`100`, > 0). No
`--bufsize`.

**Saturation ceiling.** rdoperf does not drain during the sleep, and a `put()`
waits until the free space is at least the put size. A fast producer therefore
pins the reading at `floor((D−1)/P)·P / window`, where `D` is the ring's data
size and `P` the bytes per `put()` (for ringsend: the whole items that fit in
`--bufsize`). Use a ring large enough that the producer cannot fill it within
one interval (`ringsend --create --ring-mbytes`).

Start the producer first and let it create the ring — rdoperf needs the ring to
exist, and attaching before `ringsend --create` replaces an old ring leaves it
watching the orphaned one:

```
$DAQBIN/perftools/ringsend --ring=myring --datasize=1024 --create --ring-mbytes=2048 &
sleep 1
$DAQBIN/perftools/rdoperf --ring=myring --logfile=rdo.log
kill %1                                   # ringsend runs until killed
```

### `fragsrcperf` — ring fragment source throughput (meter `ringfragsrc`)

Poses as an event builder: listens on `--port` (not advertised to the port
manager), accepts one ring fragment source (`ringFragmentSource`), and reads its
messages — an 8-byte header (body size, message type; the type is ignored) and
the body — acking each with `OK\n`. A *block* is one message, normally a chunk
of many fragments. The CONNECT message and the first data block are not timed;
each pass times `--blocks` messages and counts their body bytes (EVB fragment
headers + ring items; not the 8-byte message header). The timed loop also
allocates a zero-filled buffer for each message body and writes the ack, so
the consumer is cheap but not free. If the source disconnects mid-run,
fragsrcperf exits 1 with no summary. The listener sets `SO_REUSEADDR`, so
back-to-back runs can reuse the same `--port` while the previous connection is
in `TIME_WAIT`.

Options: `--port=PORT` *(required)*; `--blocks=N` *(required, > 1)*. No
`--bufsize`.

A run needs three processes: a ring producer, `ringFragmentSource` reading that
ring, and fragsrcperf. `--evbport` must be the literal port (its default,
`managed`, uses the port manager); `--expectbodyheaders` avoids needing
`--timestampextractor` (ringsend items carry body headers):

```
# 30 passes x 16 messages of ~32 MiB (128 MiB ring) = ~16 GB
$DAQBIN/perftools/fragsrcperf --port=9000 --blocks=16 --nsamples=30 --logfile=frag.log &
$DAQBIN/perftools/ringsend --ring=fragring --datasize=4096 --create --ring-mbytes=128 &
sleep 1                                  # let ringsend create the ring
$DAQBIN/ringFragmentSource --evbhost=localhost --evbport=9000 --info=perftest \
    --ids=0 --ring=tcp://localhost/fragring --expectbodyheaders
# when fragsrcperf exits, ringFragmentSource aborts on the closed socket (expected);
# then: kill %2
```

### `bufferedoutperf` — buffered file-write throughput (no meter)

Writes `--mbytes` MiB to `--filename` through `io::CBufferedOutput`, for
`--nsamples` timed passes (each truncates and rewrites the file), and appends
one summary (same format) to `--logfile`. Each pass times the whole output
object's life: constructing it (a pool of 10 `--buffersize` buffers and an
output thread), the `put()`s, and its destructor (drain the queued buffers,
free the pool, and a fixed 1 ms sleep) — plus `fsync(2)` with `--fsync`.
Without `--fsync`, data only reaches the **page cache** (measures buffering, not
media); write past RAM and/or use `--fsync` for the real device rate. Point `--filename` at the target storage —
a file under `/tmp` is often **tmpfs (RAM)**.

| option | meaning | default |
|--------|---------|---------|
| `--mbytes=M` | MiB written per pass *(required)* | — |
| `--filename=FILE` | output file *(required)* | — |
| `--buffersize=K` | output buffer size in KiB (bytes per `write(2)`) | `8192` |
| `--writesize=BYTES` | bytes per `put()` (memcpy into the buffer) | `8192` |
| `--nsamples=N` | timed passes (per-pass stats over them) | `1` |
| `--fsync` | fsync inside the timed region (durable-write rate) | *off* |
| `--logfile=PATH` | append the summary (nothing without it) | — |

```
$DAQBIN/perftools/bufferedoutperf --mbytes=1024 --filename=./out.dat --logfile=bop.log
```

## Data generators

Feed the tools above (or other DAQ stages). `pipesend`, `ritemsource`,
`runmaker`, and `fragmaker` write to stdout; `socksend` connects out over TCP;
`ringsend` puts into a ring. The stdout generators run until the consumer exits
(SIGPIPE), except `runmaker`, which stops after `--mbytes`; `socksend` runs until
the peer closes; `ringsend` runs until killed (with no consumer attached it never
blocks).

### `pipesend` — byte stream to stdout (feeds `pipeperf`)

Writes zero-filled `--bufsize`-byte blocks to stdout forever (ends via SIGPIPE
when the consumer closes — normal). `--bufsize=BYTES` (default `104857600`,
100 MiB).

```
$DAQBIN/perftools/pipesend | $DAQBIN/perftools/pipeperf --logfile=pipe.log
```

### `socksend` — byte stream over TCP (feeds `sockperf`)

Connects to `--host`/`--port` and streams `--bufsize`-byte writes until the
consumer closes or resets the connection (reported, exit `0`; SIGPIPE is ignored
so a close is seen as a failed write; setup failures exit non-zero).

Options: `--host=HOST` *(required)*, `--port=PORT` *(required)*,
`--bufsize=BYTES` (100 MiB), `--sndbuf=BYTES` sets `SO_SNDBUF` before connecting
(disables send-buffer autotuning; capped at `net.core.wmem_max` — see
`--rcvbuf`).

```
$DAQBIN/perftools/socksend --host=localhost --port=9000
```

### `ritemsource` — ring-item stream to stdout

Endless `PHYSICS_EVENT` ring items with body headers and incrementing
timestamps.

Options: `--datasize=N` *(required)* payload bytes/item; `--sid=N` (`0`);
`--tsinc=N` (`1`); `--bufsize=BYTES` (`1048576`, 1 MiB) buffer built and written
per pass — **must hold ≥ one full ring item** (`RingItemHeader` + `BodyHeader` +
`--datasize`), or the tool exits with an error instead of spinning.

```
$DAQBIN/perftools/ritemsource --datasize=100 | some-consumer
```

### `ringsend` — ring items into a ring buffer (feeds `rdoperf`)

The ring analog of `pipesend`/`socksend`: builds the same items as `ritemsource`
but `put()`s them **directly into a ring** (no pipe), so `rdoperf` measures the
ring input rate alone.

Options: `--ring=NAME` *(required)*; `--datasize=N` *(required)* payload
bytes/item (the item adds a 28-byte header); `--rate=MBPS` target rate in 10⁶
bytes/s of total ring data, headers included (omit or ≤ 0 = full speed; paced by
sleeping to a deadline after each `put()`, so it never exceeds the target);
`--create` (re)creates the ring first (any existing one is removed; removing a
ring owned by another user fails and ringsend exits) — without it the ring must
already exist; `--ring-mbytes=M` (`8`) ring size in MiB, used only with
`--create`; `--sid`/`--tsinc`/`--bufsize` as for `ritemsource` (same
≥ one-item rule); `--tsoffset=T` (`0`) adds a constant to every timestamp (e.g. a
per-source skew); `--tsjitter=J` (`0`) adds a uniform random 0…J−1 ticks to each
timestamp, seeded from `--sid` so runs repeat (J ≤ `--tsinc` keeps timestamps
strictly increasing; larger is rejected). Each `put()` is the whole items that fit in `--bufsize`, which
must be smaller than the ring.

```
# create a 64 MiB ring and stream 4096-byte payloads into it at 500 MB/s (10^6)
$DAQBIN/perftools/ringsend --ring=myring --datasize=4096 --create \
    --ring-mbytes=64 --rate=500
```

### `runmaker` — a complete run to stdout

A `BEGIN_RUN`, `--mbytes` MiB of event data (rounded up to whole buffers), then
an `END_RUN`, then exits.

Options: the item options of `ritemsource` (`--datasize` *(required)*, `--sid`,
`--tsinc`, `--bufsize` — same ≥ one-item rule) plus `--mbytes=M` *(required)*.

```
$DAQBIN/perftools/runmaker --datasize=100 --mbytes=1024 | some-consumer
```

### `fragmaker` — event-builder fragments to stdout (for glom)

A stream of event-builder fragments (fragment header + ring item) to
performance-test glom.

Options: `--payload-size=N` *(required, ≥ 8)* bytes per ring item, including
its 8-byte header (no body header); `--tsdelta=N` *(required, ≠ 0)* timestamp
tick between fragments; `--bufsize=BYTES` (`1048576`, 1 MiB) — must hold at least
one fragment (`payload-size` + 20 bytes); a smaller value is rejected.

```
$DAQBIN/perftools/fragmaker --payload-size=100 --tsdelta=1 | glom ...
```

## File / correctness checkers (diagnostic, not performance)

### `checkevfiles` — `PHYSICS_EVENT` timestamp check

Reads the `run-NNNN-SS.evt` segments in the cwd via the data-source factory and
checks that the `PHYSICS_EVENT` body-header timestamps run 1, 2, 3, …;
mismatches and progress go to stderr. Exit status is 0 unless the command line
is bad, so it does not signal mismatches.

Options: `--run=NNNN` *(required)* (segments must be in the cwd).

```
$DAQBIN/perftools/checkevfiles --run=123
```

### `evbfilecheck` — event-builder output check

Checks event-builder output under strong assumptions: two sources with ids 0
and 2, four fragments per event, event timestamps advancing by 2, glom
timestamp policy `last`, all sources in coincidence except at end of run.
Offending events go to `badItems.txt` (created in the cwd); otherwise it prints
only errors. With a `tcp:` source it never exits.

Options: `--source=URI` *(required)* — the `file:` or `tcp:` URI to read.

```
$DAQBIN/perftools/evbfilecheck --source=file://./run-0123-00.evt
```

## Test / helper

### `metertest` — meter-server smoke test

Connects to `localhost:2000`, registers a linear 0–100 meter named `test`, and
random-walks it once a second until interrupted. No options (arguments,
including `--help`, are ignored). Use it to confirm the meter server and GUI
work before wiring up real data paths.

```
$DAQBIN/perftools/meterserver.tcl 2000     # terminal 1
$DAQBIN/perftools/metertest                # terminal 2
```
