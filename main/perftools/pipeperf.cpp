/*
    This software is Copyright by the Board of Trustees of Michigan
    State University (c) Copyright 2017.

    You may use this software under the terms of the GNU public license
    (GPL).  The terms of this license are described at:

     http://www.gnu.org/licenses/gpl.txt

     Authors:
        Ron Fox
        Giordano Cerriza
        Aaron Chester
        FRIB
        Michigan State University
        East Lansing, MI 48824-1321
*/

/** @file  pipeperf.cpp
 *  @brief Measure performance of pipe data transfers.
 *  @details
 *  Measures the byte/sec through a unix pipe over a fixed number of passes.
 *
 *  Options (see pipeperf.ggo / --help):
 *    --blocksize  bytes read (and timed) per measurement pass (default 4MB).
 *    --nsamples   number of passes to run (default 1000); bounds the test.
 *    --warmup-seconds  untimed whole passes for this many seconds before the
 *                 clock starts (default 0), timed from the end of the first
 *                 of them so waiting for the producer does not count; keeps a
 *                 feeding pipeline's start-up out of the summary whatever the
 *                 pass size or rate.
 *    --bufsize    largest single read() request in bytes (default 4MB).
 *    --meter-host meter-server host; omit to disable the meter GUI (log only).
 *    --meter-port meter-server port (default 2000).
 *    --logfile    file the run summary is appended to.
 *    --verbose    print each pass's measurement to stderr (off by default).
 *    --pipe-size  resize the stdin pipe (F_SETPIPE_SZ) in bytes (rounded up to
 *                 a power of two; above /proc/sys/fs/pipe-max-size an
 *                 unprivileged call fails and pipeperf exits).
 *
 *  The --blocksize (4MB) default is tuned for a steady-state throughput test:
 *  the block is large enough that the fixed per-pass overhead (two clock reads
 *  and a division, all outside the timed region) is negligible. --bufsize caps
 *  each read() request and sizes the read buffer (allocated as the smaller of
 *  bufsize and blocksize). A read returns at most what is in the pipe (<= its
 *  capacity, ~64KiB by default). The request relative to that capacity sets the
 *  regime: a --bufsize below the capacity leaves data in the pipe, so writer
 *  and reader overlap; at or above it each read empties the pipe and the two
 *  run in lock-step (slower; the 4MB defaults are in this regime). --pipe-size
 *  moves that boundary.
 *
 *  Typical use (defaults give a steady-state test):
 *    pipesend | pipeperf --logfile=run.log
 */

#include <errno.h>
#include <fcntl.h>
#include <iostream>
#include <memory>
#include <stdint.h>
#include <stdlib.h>
#include <string>
#include <time.h>
#include <unistd.h>
#include <vector>

#include <Exception.h>

#include "MeterApi.h"
#include "StatsLog.h"
#include "pipeperf_cmdline.h"
#include "utils.h"

// Read and time one pass of 'blocksize' bytes from stdin, in chunks of at most
// 'bufsize'.  Returns true and fills rate/outBytes/outNs on a full pass;
// returns false on EOF (the sender closed the pipe), leaving the incomplete
// pass to be discarded by the caller.
static bool measure(long blocksize, uint8_t *buf, long bufsize, bool verbose,
                    double &rate, uint64_t &outBytes, uint64_t &outNs) {
  long nread = 0;

  timespec start, stop;
  clock_gettime(CLOCK_REALTIME, &start);
  while (nread < blocksize) {
    long want = blocksize - nread;
    if (want > bufsize)
      want = bufsize; // never read past the buffer or past blocksize.
    ssize_t n = read(STDIN_FILENO, buf, want);
    if (n < 0) {
      if (errno == EINTR)
        continue; // interrupted by a signal; retry.
      perror("pipeperf: read");
      exit(EXIT_FAILURE);
    }
    if (n == 0)
      return false; // EOF: pipe closed before the pass completed.
    nread += n;
  }
  clock_gettime(CLOCK_REALTIME, &stop);
  uint64_t ns = hrDiff(stop, start);
  rate = double(nread) / ns * 1.0e9;

  if (verbose)
    std::cerr << "pipeperf: read " << nread << " bytes in " << ns
              << "ns for: " << rate << " Bytes/sec\n";

  outBytes = nread;
  outNs = ns;

  return true;
}

int main(int argc, char **argv) {
  struct gengetopt_args_info args;
  if (cmdline_parser(argc, argv, &args) != 0)
    exit(EXIT_FAILURE);
  if (args.warmup_seconds_arg < 0) {
    std::cerr << "pipeperf: --warmup-seconds must be >= 0\n";
    exit(EXIT_FAILURE);
  }

  if (args.pipe_size_given) {
    // Resize the pipe's kernel buffer.  The kernel rounds up to a power of two
    // and returns the actual capacity set.  A request above
    // /proc/sys/fs/pipe-max-size fails (EPERM) unless privileged; that is
    // fatal here.
    int actual = fcntl(STDIN_FILENO, F_SETPIPE_SZ, (int)args.pipe_size_arg);
    if (actual < 0) {
      perror("pipeperf: F_SETPIPE_SZ");
      exit(EXIT_FAILURE);
    }
    if (args.verbose_flag)
      std::cerr << "pipeperf: stdin pipe capacity set to " << actual
                << " bytes\n";
  }

  // Each read requests at most --bufsize bytes; a pass never needs more than
  // --blocksize, so the buffer only has to be as large as the smaller of the
  // two (avoids over-allocating when bufsize > blocksize).
  long bufbytes = args.bufsize_arg < args.blocksize_arg ? args.bufsize_arg
                                                        : args.blocksize_arg;
  std::vector<uint8_t> buffer(bufbytes);
  std::string logpath = args.logfile_given ? args.logfile_arg : "";

  std::unique_ptr<Meter> pMeter;
  try {
    if (args.meter_host_given)
      pMeter.reset(new Meter(args.meter_host_arg, args.meter_port_arg, "pipe",
                             1.0, 1.0e10, true));
  } catch (CException &e) {
    std::cerr << "pipeperf: cannot connect to meter server: " << e.ReasonText()
              << std::endl;
    exit(EXIT_FAILURE);
  }

  StatsLog stats("pipe");

  // Untimed warm-up: --warmup-seconds of whole passes before the clock starts
  // (absorbs pipeline start-up, e.g. evbperf).  The warm-up clock starts when
  // the first of these passes ends, so waiting for the producer to start does
  // not count (as in fragsrcperf, which starts after the first block).  Input
  // ending during warm-up leaves nothing to measure.
  if (args.warmup_seconds_arg > 0) {
    timespec w0, w1;
    bool started = false;
    while (true) {
      double rate;
      uint64_t bytes, ns;
      if (!measure(args.blocksize_arg, buffer.data(), bufbytes, false, rate,
                   bytes, ns)) {
        std::cerr << "pipeperf: end of input during warm-up.\n";
        exit(EXIT_FAILURE);
      }
      clock_gettime(CLOCK_REALTIME, &w1);
      if (!started) {
        w0 = w1;
        started = true;
      } else if (hrDiff(w1, w0) >= args.warmup_seconds_arg * 1.0e9) {
        break;
      }
    }
  }

  timespec tStart, tNow;
  clock_gettime(CLOCK_REALTIME, &tStart);
  for (long i = 0; i < args.nsamples_arg; ++i) {
    double rate;
    uint64_t bytes, ns;
    if (!measure(args.blocksize_arg, buffer.data(), bufbytes, args.verbose_flag,
                 rate, bytes, ns)) {
      std::cerr << "pipeperf: end of input after " << stats.samples()
                << " sample(s); stopping early.\n";
      break;
    }
    if (pMeter)
      pMeter->set(rate);
    stats.add(bytes, ns);
  }
  clock_gettime(CLOCK_REALTIME, &tNow);
  double elapsed = hrDiff(tNow, tStart) / 1.0e9;

  stats.writeSummary(logpath, elapsed);

  return 0;
}
