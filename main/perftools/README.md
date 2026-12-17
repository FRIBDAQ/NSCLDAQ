# NSCLDAQ perftools

Tools for performance testing and basic diagnostics on individual pieces of
NSCLDAQ: pipes, sockets, ring buffers, the event builder's inputs, file
output.

> **Not built by a normal NSCLDAQ build.** Enable with `--enable-perftools`
> (autotools) or `-DENABLE_PERFTOOLS=ON` (cmake). Installed, they land in
> `$DAQBIN/perftools`, separate from the normal NSCLDAQ programs.

- **Setup:** source `daqsetup.bash` for the NSCLDAQ version under test (it
  sets `DAQBIN`, `DAQTCLLIBS`, …). Then run `$DAQBIN/perftools/<tool>`.
- **Options:** every tool except `metertest` takes GNU-style long options
  (`--name=value`), `--help` (options and defaults) and `--version`.
  `meterserver.tcl` takes a positional port.
- **Units:**

  | where | unit |
  |---|---|
  | `--mbytes`, `--ring-mbytes` | MiB (2²⁰ bytes) |
  | `--buffersize` | KiB (2¹⁰ bytes) |
  | `ringsend --rate` | 10⁶ bytes/s |
  | summary block `aggregate` | bytes/s, with MiB/s in parentheses |
  | harnesses and `summarize.py` | MB/s = 10⁶ bytes/s |

- **Methodology and how to read results:** `docs/README.md` in
  `/aaron/dev/nscldaq_perftests` (chapters: tools, test design, results,
  conclusions, open items).
- **Harness** (Python, in `/aaron/dev/nscldaq_perftests`):

  | script | role |
  |---|---|
  | `pipeperf.py`, `sockperf_local.py`, `sockperf_remote.py`, `bufferedoutput.py`, `rdoperf.py`, `fragsrcperf.py` | sweeps of one tool each |
  | `evbperf.py` | event builder: Orderer \| glom, timed by `pipeperf` |
  | `run_all.py` | the whole suite |
  | `summarize.py`, `make_plots.py`, `evb_plots.py` | statistics and figures |
  | `placement.py` | per-trial record of where each thread ran |
  | `ringformat.py` | ring item and fragment header sizes |
  | `stacksample.py` | gdb stack sampling of a live process, per named thread, when `perf` is not allowed |

## Tools at a glance

| tool | kind | summary |
|------|------|---------|
| [`pipeperf`](#pipeperf--unix-pipe-throughput-meter-pipe) | measure | throughput of a Unix pipe |
| [`sockperf`](#sockperf--tcp-socket-throughput-meter-socket) | measure | throughput of a TCP socket |
| [`rdoperf`](#rdoperf--ring-buffer-input-rate-meter-the-ring-name) | measure | rate of data arriving into a ring buffer |
| [`fragsrcperf`](#fragsrcperf--ring-fragment-source-throughput-meter-ringfragsrc) | measure | throughput of a ring fragment source (poses as an event builder) |
| [`bufferedoutperf`](#bufferedoutperf--buffered-write-throughput-to-a-file-or-pipe-no-meter) | measure | throughput of `io::CBufferedOutput` to a file or stdout (a pipe) |
| [`pipesend`](#pipesend--byte-stream-to-stdout-feeds-pipeperf) | generator | byte stream to stdout (feeds `pipeperf`) |
| [`socksend`](#socksend--byte-stream-over-tcp-feeds-sockperf) | generator | byte stream over TCP (feeds `sockperf`) |
| [`ritemsource`](#ritemsource--ring-item-stream-to-stdout) | generator | stream of `PHYSICS_EVENT` ring items (to stdout) |
| [`ringsend`](#ringsend--ring-items-into-a-ring-buffer-feeds-rdoperf) | generator | `PHYSICS_EVENT` ring items straight into a ring (feeds `rdoperf`) |
| [`runmaker`](#runmaker--a-complete-run-to-stdout) | generator | a complete run: begin / data / end |
| [`fragmaker`](#fragmaker--event-builder-fragments-to-stdout-for-glom) | generator | event-builder fragments (to test glom) |
| [`checkevfiles`](#checkevfiles--physics_event-timestamp-check) | checker | checks `PHYSICS_EVENT` timestamps increment by one |
| [`evbfilecheck`](#evbfilecheck--event-builder-output-check) | checker | checks event-builder output correctness |
| [`metertest`](#metertest--meter-server-smoke-test) | test | meter-server smoke test |

## Test dependencies

Some tests measure one mechanism on its own. Others chain several, and their
results depend on every piece in the chain.

- Run the independent tests first.
- Read a composite test against the results of the pieces it contains.
- When a piece changes (code or measured behaviour), re-run every test that
  contains it.

**Fully independent:** one mechanism, no other tested component in the path.

| test (harness) | path | mechanism measured |
|----------------|------|--------------------|
| `pipeperf` (`pipeperf.py`) | `pipesend \| pipeperf` | Unix pipe (kernel) |
| `sockperf` (`sockperf_local.py`) | `socksend → sockperf` over loopback | TCP socket (kernel) |
| `bufferedoutperf` file modes (`bufferedoutput.py`) | `bufferedoutperf → file` | `io::CBufferedOutput` + page cache / device (`--fsync`) |
| `rdoperf` (`rdoperf.py`) | `ringsend → ring`, `rdoperf` monitors | ring buffer `put()` path; also the ceiling of `ringsend`, the producer used by every ring test below |

**Not independent:** composites, with the pieces they contain.

| test (harness) | path | contains |
|----------------|------|----------|
| `bufferedoutperf --stdout` (`bufferedoutput.py`, pipe mode) | `bufferedoutperf \| pipeperf` | `CBufferedOutput` + Unix pipe |
| `fragsrcperf` (`fragsrcperf.py`) | `ringsend → ring → ringFragmentSource → fragsrcperf` | `ringsend`/ring put (rdoperf) + ring read by `ringFragmentSource` + TCP socket (sockperf) |
| `evbperf` (`evbperf.py`) | N × (`ringsend → ring → ringFragmentSource`) → `Orderer \| glom \| pipeperf` | fragsrcperf's ring → source → socket path, N times + Orderer (sort) + Unix pipe Orderer → glom (pipeperf) + glom's `CBufferedOutput` to a pipe (bufferedoutperf pipe mode) + Unix pipe glom → pipeperf |

- **fragsrcperf vs evbperf:** they differ in the consumer of the source's
  messages: fragsrcperf's minimal reader vs the Orderer. The fragsrcperf
  result is the source's rate into an idealised consumer, the reference for
  the evbperf input side.
- **Suite order** (`run_all.py` `STEPS`) follows these tables: pipe, sock,
  bufout, rdo, then fragsrc, then evb.
- **Planned, not built yet:** a ring-read test (independent); stdintoring and
  eventlog tests (composites). See the test plan in
  `docs/2_test_design.md`.

## Output: logs and the meter

The four metered tools (`pipeperf`, `sockperf`, `rdoperf`, `fragsrcperf`)
report in two independent ways. `bufferedoutperf` writes the same log but has
no meter.

| option | what it is | notes |
|---|---|---|
| `--logfile=PATH` | **the measurement** | Appends a summary block (below). **Without it nothing is recorded.** Use it for every real run. |
| `--meter-host=HOST` | **a live view, not data** | Pushes instantaneous bytes/sec to a meter server, which draws a needle gauge per meter. No statistics, nothing recorded. Start the server first: a tool exits if it cannot reach it. |

Pass both to watch the needle while the log captures the results.

### The meter server

```
$DAQBIN/perftools/meterserver.tcl 2000        # listen port
```

- **Starts empty.** A gauge appears when a tool registers its meter. Empty
  means up and waiting, not broken.
- Prints `Connected to client ...` as tools attach.
- Finds `meter.tcl` beside itself, so it runs from any directory.
- **Needs** a display (`$DISPLAY`) and the Tcl packages `Tk`, `snit` and
  NSCLDAQ's `bindDown` (under `$DAQTCLLIBS/widgets`).
- Nothing adds `$DAQTCLLIBS` to the Tcl path. If it reports
  `can't find package bindDown`, run it as
  `TCLLIBPATH=$DAQTCLLIBS $DAQBIN/perftools/meterserver.tcl 2000`.

### The summary block

- **The headline is the aggregate:** total bytes ÷ total measured time.
  - The single per-run (per-trial) datum.
  - Printed at high precision, so a repeat harness can difference aggregates
    across runs for a mean ± CI without being quantization-limited.
- **Per-pass mean, min/max and stdev are single-run context only.**
  - Pass-to-pass variation within one run (one sample per pass, each pass
    many reads), not run-to-run variation.
  - Stdev is the sample stdev (n − 1), with its CV. It needs ≥ 2 samples, so
    with `--nsamples=1` it reads `n/a`.
- The value in parentheses is MiB/s.

Illustrative (sockperf defaults, 1000 passes of 8 MiB):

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
| `-n`, `--nsamples=N` | measurement passes, then summarize and exit | `1000` |
| `-l`, `--logfile=PATH` | append the summary here (nothing recorded without it) | — |
| `-H`, `--meter-host=HOST` | meter server host (omit → no GUI) | *(none)* |
| `-P`, `--meter-port=PORT` | meter server port | `2000` |
| `-v`, `--verbose` | print each pass (stderr; rdoperf: stdout) | *off* |

`--bufsize` and the *what-to-measure* options are per tool; see each below.

## Measuring tools

### `pipeperf` — Unix pipe throughput (meter `pipe`)

- Reads `--blocksize` bytes from stdin per pass and times it.
- If the sender closes the pipe early, it stops and summarizes the samples so
  far.

| option | meaning | default |
|---|---|---|
| `-b`, `--blocksize=BYTES` | bytes read and timed per pass | 4 MiB |
| `-B`, `--bufsize=BYTES` | request per `read()`; a read returns at most what is in the pipe (≤ the pipe capacity) | 4 MiB |
| `--pipe-size=BYTES` | stdin pipe capacity via `F_SETPIPE_SZ`, rounded up to a power of two; above `/proc/sys/fs/pipe-max-size` an unprivileged call fails and pipeperf exits | not set (pipe unchanged) |
| `--warmup-seconds=S` | seconds of whole passes read untimed before the clock starts, timed from the end of the first of them; keeps a feeding pipeline's start-up out of a steady-state measurement, whatever the pass size or rate | 0 |

**The request relative to the pipe capacity sets the regime:**

| request | baseline, pipesend writer (MB/s) |
|---|---|
| < capacity | 2150–2680 |
| ≥ capacity | 970–1120 (the defaults, 4 MiB vs a 64 KiB pipe, are here) |

- **The writer's size matters too.** With bufferedoutperf as the writer,
  writes up to the pipe size are fast and larger writes are slow, as with
  pipesend's 100 MiB writes (baseline).

```
$DAQBIN/perftools/pipesend | $DAQBIN/perftools/pipeperf --logfile=pipe.log
```

### `sockperf` — TCP socket throughput (meter `socket`)

- Listens on `--port`, accepts one connection from the sender (`socksend`),
  and times reads.
- **Two processes:** start the receiver, then the sender.
- If the sender closes the connection mid-run, it summarizes what it got. A
  reset or other read error exits 1 with no summary.
- The listener sets `SO_REUSEADDR`, so back-to-back runs can reuse `--port`
  while the previous connection is in `TIME_WAIT`.

| option | meaning | default |
|---|---|---|
| `-p`, `--port=PORT` | port to listen on | *required* |
| `-b`, `--blocksize=BYTES` | bytes per pass | 8 MiB |
| `-B`, `--bufsize=BYTES` | cap on each `read()` | 8 MiB |
| `--warmup-seconds=S` | seconds of whole passes read untimed before the clock starts, timed from the end of the first of them | 0 |
| `-R`, `--rcvbuf=BYTES` | sets `SO_RCVBUF` on the listener before `listen()`; the accepted socket inherits it | not set |

- **`--rcvbuf`:** per tcp(7), setting it disables TCP receive-buffer
  autotuning and is capped at `net.core.rmem_max`. Its effect on the rate is
  not measured here.

```
$DAQBIN/perftools/sockperf --port=9000 --logfile=sock.log   # receiver
$DAQBIN/perftools/socksend --host=localhost --port=9000     # sender, another shell
```

### `rdoperf` — ring buffer input rate (meter: the ring name)

- Attaches to an existing ring as a consumer and takes `--nsamples` samples.
  Each sample:
  1. empties the ring (`skip`, no copy-out);
  2. sleeps `--interval-ms`;
  3. counts the bytes that arrived.
- **Rate** = bytes / timed window. The window includes the `skip` and any
  sleep overshoot, so it is ≥ the interval.
- Measures the producer's fill rate, not a copying consumer.
- Requires a realtime-clock resolution finer than interval/10.

| option | meaning | default |
|---|---|---|
| `-r`, `--ring=NAME` | ring to monitor | *required* |
| `-i`, `--interval-ms=MS` | milliseconds between samples (> 0) | `100` |
| `--warmup-seconds=S` | seconds of emptying the ring every interval, unmeasured, before the samples; keeps the producer's start-up out (its first lap of a newly created ring is slow: every page is touched for the first time) | 0 |

No `--bufsize`.

**Saturation ceiling:**
- rdoperf does not drain during the sleep. A `put()` waits until the free
  space is at least the put size.
- A fast producer therefore pins the reading at `floor((D−1)/P)·P / window`.
  - `D`: the ring's data size.
  - `P`: bytes per `put()` (for ringsend: the whole items that fit in
    `--bufsize`).
- Use a ring large enough that the producer cannot fill it within one
  interval (`ringsend --create --ring-mbytes`).

**Start the producer first** and let it create the ring:
- rdoperf needs the ring to exist.
- Attaching before `ringsend --create` replaces an old ring leaves rdoperf
  watching the orphaned one.

```
$DAQBIN/perftools/ringsend --ring=myring --datasize=1024 --create --ring-mbytes=2048 &
sleep 1
$DAQBIN/perftools/rdoperf --ring=myring --logfile=rdo.log
kill %1                                   # ringsend runs until killed
```

### `fragsrcperf` — ring fragment source throughput (meter `ringfragsrc`)

- **Poses as an event builder.** Listens on `--port` (not advertised to the
  port manager) and accepts one ring fragment source (`ringFragmentSource`).
- **Reads its messages:** an 8-byte header (body size, message type; the type
  is ignored) and the body. Acks each with `OK\n`.
- **A block is one message,** normally a chunk of many fragments.
- **Untimed:** the CONNECT message and the first data block.
- **Each pass** times `--blocks` messages, or with `--bytes=N` whole messages
  until at least N body bytes.
  - Counts body bytes: EVB fragment headers + ring items. Not the 8-byte
    message header.
  - Use `--bytes` when the message size is not known in advance: it depends
    on the source's input rate.
- **The timed loop also** allocates a
  zero-filled buffer for each message body and writes the ack.
- If the source disconnects mid-run, fragsrcperf exits 1 with no summary.
- The listener sets `SO_REUSEADDR`, so back-to-back runs can reuse `--port`
  while the previous connection is in `TIME_WAIT`.

| option | meaning | default |
|---|---|---|
| `-p`, `--port=PORT` | port to listen on | *required* |
| `-b`, `--blocks=N` | messages per pass (> 1); exactly one of this and `--bytes` | — |
| `-B`, `--bytes=N` | body bytes per pass (> 0); a pass ends with the message that reaches it | — |
| `-W`, `--warmup-seconds=S` | seconds of whole messages read untimed after the first data block, before the clock starts; keeps the pipeline's start-up out, whatever the pass size or rate | 0 |

No `--bufsize`.

**A run needs three processes:** a ring producer, `ringFragmentSource`
reading that ring, and fragsrcperf.
- `--evbport` must be the literal port. Its default, `managed`, uses the port
  manager.
- `--expectbodyheaders` avoids needing `--timestampextractor` (ringsend items
  carry body headers).

```
# 30 passes x 16 messages; a message is everything in the ring up to its
# wrap point (at least ring/4 = 32 MiB here after a wait), so sizes vary
$DAQBIN/perftools/fragsrcperf --port=9000 --blocks=16 --nsamples=30 --logfile=frag.log &
$DAQBIN/perftools/ringsend --ring=fragring --datasize=4096 --create --ring-mbytes=128 &
sleep 1                                  # let ringsend create the ring
$DAQBIN/ringFragmentSource --evbhost=localhost --evbport=9000 --info=perftest \
    --ids=0 --ring=tcp://localhost/fragring --expectbodyheaders
# when fragsrcperf exits, ringFragmentSource aborts on the closed socket (expected);
# then: kill %2
```

### `bufferedoutperf` — buffered write throughput to a file or pipe (no meter)

- Writes `--mbytes` MiB through `io::CBufferedOutput` to `--filename`, or
  with `--stdout` to standard output.
- Runs `--nsamples` timed passes. To a file, each pass truncates and rewrites
  it; to a pipe, each writes `--mbytes` more.
- Appends one summary (same format) to `--logfile`.
- **Each pass times the output object's whole life:**
  - constructing it: a pool of 10 `--buffersize` buffers and an output
    thread;
  - the `put()`s;
  - its destructor: drain the queued buffers, free the pool, a fixed 1 ms
    sleep;
  - `fsync(2)`, with `--fsync`.

| target | measures |
|---|---|
| file, no `--fsync` | the **page cache**: buffering, not media |
| file, `--fsync` | includes writing to the device |
| `--stdout` into a pipe | a model of glom's output path: glom writes its stdout through `CBufferedOutput`, stdintoring reads it; the reader sets the pace, and a pass ends when its last write is accepted by the pipe |

- **Point `--filename` at the target storage.** A file under `/tmp` is often
  **tmpfs (RAM)**.

| option | meaning | default |
|--------|---------|---------|
| `-m`, `--mbytes=M` | MiB written per pass *(required)* | — |
| `-f`, `--filename=FILE` | output file *(exactly one of this and `--stdout`)* | — |
| `-s`, `--stdout` | write to standard output (e.g. a pipe); not with `--fsync` | *off* |
| `-b`, `--buffersize=K` | output buffer size in KiB (bytes per `write(2)`) | `8192` |
| `-w`, `--writesize=BYTES` | bytes per `put()` (memcpy into the buffer) | `8192` |
| `-n`, `--nsamples=N` | timed passes (per-pass stats over them) | `1` |
| `-F`, `--fsync` | fsync inside the timed region (durable-write rate) | *off* |
| `-l`, `--logfile=PATH` | append the summary (nothing without it) | — |
| `--warmup-seconds=S` | before the timed passes, write untimed for S seconds (timed from the end of the first MiB), then drain; no fsync; a file is emptied by the first pass | `0` |
| `--progress-mbytes=N` | every N MiB within a pass, print bytes and time to stderr; a final line covers the rest of the pass (drain, fsync) | `0` (off) |

```
$DAQBIN/perftools/bufferedoutperf --mbytes=1024 --filename=./out.dat --logfile=bop.log
# glom-like output into a pipe, read as stdintoring does (1 MiB reads, 1 MiB pipe):
$DAQBIN/perftools/bufferedoutperf --mbytes=1024 --stdout --logfile=bop.log \
  | $DAQBIN/perftools/pipeperf --blocksize=1048576 --nsamples=1024 --bufsize=1048576 --pipe-size=1048576
```

## Data generators

Feed the tools above (or other DAQ stages).

| generator | writes to | runs until |
|---|---|---|
| `pipesend` | stdout | the consumer exits (SIGPIPE) |
| `ritemsource` | stdout | the consumer exits (SIGPIPE) |
| `fragmaker` | stdout | the consumer exits (SIGPIPE) |
| `runmaker` | stdout | `--mbytes` written |
| `socksend` | TCP | the peer closes |
| `ringsend` | a ring | killed (with no consumer attached it never blocks) |

### `pipesend` — byte stream to stdout (feeds `pipeperf`)

- Writes zero-filled `--bufsize`-byte blocks to stdout forever.
- Ends via SIGPIPE when the consumer closes (normal).

| option | meaning | default |
|---|---|---|
| `--bufsize=BYTES` | bytes per `write()` | `104857600` (100 MiB) |

```
$DAQBIN/perftools/pipesend | $DAQBIN/perftools/pipeperf --logfile=pipe.log
```

### `socksend` — byte stream over TCP (feeds `sockperf`)

- Connects to `--host`/`--port` and streams `--bufsize`-byte writes.
- Runs until the consumer closes or resets the connection: reported, exit
  `0`. SIGPIPE is ignored, so a close is seen as a failed write.
- Setup failures exit non-zero.

| option | meaning | default |
|---|---|---|
| `-H`, `--host=HOST` | host of the measuring peer | *required* |
| `-p`, `--port=PORT` | port of the measuring peer | *required* |
| `--bufsize=BYTES` | bytes per write | 100 MiB |
| `-S`, `--sndbuf=BYTES` | sets `SO_SNDBUF` before connecting; per tcp(7) disables send-buffer autotuning and is capped at `net.core.wmem_max`; effect not measured here | not set |

```
$DAQBIN/perftools/socksend --host=localhost --port=9000
```

### `ritemsource` — ring-item stream to stdout

Endless `PHYSICS_EVENT` ring items with body headers and incrementing
timestamps.

| option | meaning | default |
|---|---|---|
| `-d`, `--datasize=N` | payload bytes per item | *required* |
| `-s`, `--sid=N` | source id in the body headers | `0` |
| `-t`, `--tsinc=N` | timestamp increment between items | `1` |
| `--bufsize=BYTES` | buffer built and written per pass | `1048576` (1 MiB) |

- **`--bufsize` must hold ≥ one full ring item** (`RingItemHeader` +
  `BodyHeader` + `--datasize`). Otherwise the tool exits with an error
  instead of spinning.

```
$DAQBIN/perftools/ritemsource --datasize=100 | some-consumer
```

### `ringsend` — ring items into a ring buffer (feeds `rdoperf`)

- The ring analog of `pipesend` / `socksend`.
- Builds the same items as `ritemsource` but `put()`s them **directly into a
  ring** (no pipe), so `rdoperf` measures the ring input rate alone.
- Each `put()` is the whole items that fit in `--bufsize`, which must be
  smaller than the ring.

| option | meaning | default |
|---|---|---|
| `-r`, `--ring=NAME` | ring to produce into | *required* |
| `-d`, `--datasize=N` | payload bytes per item (the item adds a 28-byte header) | *required* |
| `-R`, `--rate=MBPS` | target rate in 10⁶ bytes/s of total ring data, headers included; paced by sleeping to a deadline after each `put()`, so it never exceeds the target | full speed (omitted or ≤ 0) |
| `-c`, `--create` | (re)create the ring first; any existing one is removed; removing a ring owned by another user fails and ringsend exits; without it the ring must already exist | *off* |
| `-m`, `--ring-mbytes=M` | ring size in MiB, used only with `--create` | `8` |
| `-s`, `--sid`, `-t`, `--tsinc`, `--bufsize` | as for `ritemsource` (same ≥ one-item rule) | `0`, `1`, 1 MiB |
| `--tsoffset=T` | constant added to every timestamp (e.g. a per-source skew) | `0` |
| `--tsjitter=J` | uniform random 0…J−1 ticks added to each timestamp, seeded from `--sid` so runs repeat; J ≤ `--tsinc` keeps timestamps strictly increasing, larger is rejected | `0` |

```
# create a 64 MiB ring and stream 4096-byte payloads into it at 500 MB/s (10^6)
$DAQBIN/perftools/ringsend --ring=myring --datasize=4096 --create \
    --ring-mbytes=64 --rate=500
```

### `runmaker` — a complete run to stdout

- A `BEGIN_RUN`, `--mbytes` MiB of event data (rounded up to whole buffers),
  an `END_RUN`, then exits.

| option | meaning | default |
|---|---|---|
| `-d`, `--datasize`, `-s`, `--sid`, `-t`, `--tsinc`, `--bufsize` | as for `ritemsource` (same ≥ one-item rule) | as `ritemsource` |
| `-m`, `--mbytes=M` | MiB of event data | *required* |

```
$DAQBIN/perftools/runmaker --datasize=100 --mbytes=1024 | some-consumer
```

### `fragmaker` — event-builder fragments to stdout (for glom)

- A stream of event-builder fragments (fragment header + ring item), to
  performance-test glom.

| option | meaning | default |
|---|---|---|
| `-s`, `--payload-size=N` | bytes per ring item, including its 8-byte header (no body header); ≥ 8 | *required* |
| `-t`, `--tsdelta=N` | timestamp tick between fragments; ≠ 0 | *required* |
| `--bufsize=BYTES` | fragment data block; must hold at least one fragment (`payload-size` + 20 bytes), a smaller value is rejected | `1048576` (1 MiB) |

```
$DAQBIN/perftools/fragmaker --payload-size=100 --tsdelta=1 | glom ...
```

## File / correctness checkers (diagnostic, not performance)

### `checkevfiles` — `PHYSICS_EVENT` timestamp check

- Reads the `run-NNNN-SS.evt` segments in the cwd via the data-source
  factory.
- Checks that the `PHYSICS_EVENT` body-header timestamps run 1, 2, 3, ….
- Mismatches and progress go to stderr.
- **Exit status is 0 unless the command line is bad.** It does not signal
  mismatches.

| option | meaning | default |
|---|---|---|
| `-r`, `--run=NNNN` | run number; segments must be in the cwd | *required* |

```
$DAQBIN/perftools/checkevfiles --run=123
```

### `evbfilecheck` — event-builder output check

- Checks event-builder output under strong assumptions:
  - two sources, ids 0 and 2;
  - four fragments per event;
  - event timestamps advancing by 2;
  - glom timestamp policy `last`;
  - all sources in coincidence except at end of run.
- Offending events go to `badItems.txt` (created in the cwd). Otherwise it
  prints only errors.
- With a `tcp:` source it never exits.

| option | meaning | default |
|---|---|---|
| `-s`, `--source=URI` | the `file:` or `tcp:` URI to read | *required* |

```
$DAQBIN/perftools/evbfilecheck --source=file://./run-0123-00.evt
```

## Test / helper

### `metertest` — meter-server smoke test

- Connects to `localhost:2000`, registers a linear 0–100 meter named `test`,
  and random-walks it once a second until interrupted.
- No options. Arguments, including `--help`, are ignored.
- Use it to confirm the meter server and GUI work before wiring up real data
  paths.

```
$DAQBIN/perftools/meterserver.tcl 2000     # terminal 1
$DAQBIN/perftools/metertest                # terminal 2
```
