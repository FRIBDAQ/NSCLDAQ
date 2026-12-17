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

/** @file  bufferedoutperf.cpp
 *  @brief Measure throughput of the buffered outputter to a file or a pipe.
 *  @details
 *  Writes --mbytes MiB per pass to --filename, or to standard output with
 *  --stdout, through io::CBufferedOutput and reports the achieved rate via
 *  --logfile (StatsLog format, like the other perftools).  --stdout into a
 *  pipe is glom's output path (CBufferedOutput on its stdout, read by
 *  stdintoring).
 *
 *  Options (see bufferedoutperf.ggo / --help):
 *    --buffersize output buffer size in KiB (default 8192).
 *    --writesize  size of each write in bytes (default 8192).
 *    --nsamples   number of timed passes; mean/stdev are computed across them
 *                 (default 1).  Each pass truncates and rewrites --mbytes.
 *    --mbytes     (required) MiB written per pass.
 *    --filename   file to write to.  Exactly one of --filename and --stdout.
 *    --stdout     write to standard output (e.g. a pipe) instead of a file.
 *                 Each pass writes --mbytes more to the stream; the reader
 *                 sets the pace.  Not allowed with --fsync.
 *    --fsync      fsync to disk before stopping the timer, so the rate reflects
 *                 durable writes to the device.  Without it the data only
 *                 reaches the page cache, so (for --mbytes below RAM) the rate
 *                 measures the buffering + page-cache path, NOT the storage
 *                 media.  O_DIRECT is not offered: CBufferedOutput's buffer is
 *                 malloc'd, not block-aligned, so O_DIRECT writes would fail.
 *    --logfile    append the run summary to this file (StatsLog format);
 *                 without it there is no output.
 *    --warmup-seconds  before the timed passes, write untimed through its own
 *                 CBufferedOutput for this many seconds, timed from the end
 *                 of the first MiB (so a pipe reader's start-up is not
 *                 counted), then drain it; no fsync.  A file is emptied by
 *                 the first pass's truncate.  0 (default) = none.  For
 *                 steady-state measurements.
 *    --progress-mbytes  every N MiB written within a pass, print
 *                 "bufferedoutperf: wrote B bytes in Tns" to stderr; at the
 *                 end of the pass one more line covers the rest (the drain
 *                 and any fsync; 0 bytes if the pass is a multiple of N), so
 *                 a pass's lines add up to its timed bytes and time.  0 (default) = off.  For start-up/steady-state
 *                 checks: with --nsamples=1 a pass is a whole trial.
 *
 *  Note: CBufferedOutput uses a background thread, so the timed region is
 * scoped to include its destructor (which drains that thread); with --fsync the
 * fsync is timed too.  With --stdout a pass ends when its last write is
 * accepted by the pipe, i.e. up to one pipe capacity before the reader has
 * read it.
 */

#include <fcntl.h>
#include <iostream>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
#include <vector>

#include <CBufferedOutput.h>

#include "StatsLog.h"
#include "bufferedoutperf_cmdline.h"
#include "utils.h"

int main(int argc, char **argv) {
  gengetopt_args_info args;
  if (cmdline_parser(argc, argv, &args) != 0) {
    exit(EXIT_FAILURE);
  }

  int bufferK = args.buffersize_arg;
  int writeBytes = args.writesize_arg;
  int mBytesTotal = args.mbytes_arg;
  long nsamples = args.nsamples_arg;
  bool toStdout = args.stdout_flag;

  // Exactly one output, and fsync only makes sense for a file:

  if (toStdout == (bool)args.filename_given) {
    std::cerr << "give exactly one of --filename and --stdout\n";
    exit(EXIT_FAILURE);
  }
  if (toStdout && args.fsync_flag) {
    std::cerr << "--fsync needs --filename (fsync does not apply to a pipe)\n";
    exit(EXIT_FAILURE);
  }

  // All of the sizes (and the sample count) must be > 0:

  if ((bufferK <= 0) || (writeBytes <= 0) || (mBytesTotal <= 0) ||
      (nsamples <= 0)) {
    std::cerr << "buffersize, writesize, mbytes and nsamples must all be > 0\n";
    exit(EXIT_FAILURE);
  }
  if (args.warmup_seconds_arg < 0) {
    std::cerr << "warmup-seconds must be >= 0\n";
    exit(EXIT_FAILURE);
  }
  if (args.progress_mbytes_arg < 0) {
    std::cerr << "progress-mbytes must be >= 0\n";
    exit(EXIT_FAILURE);
  }
  uint64_t progressBytes = (uint64_t)args.progress_mbytes_arg * 1024 * 1024;

  // open the file (or use stdout):

  int fd = STDOUT_FILENO;
  if (!toStdout) {
    fd = creat(args.filename_arg, S_IRUSR | S_IWUSR);
    if (fd < 0) {
      perror("File open failed");
      exit(EXIT_FAILURE);
    }
  }

  std::vector<uint8_t> data(writeBytes);
  uint64_t nToWrite = (uint64_t)mBytesTotal * 1024 * 1024; // 64-bit: mbytes
                                                           // can exceed RAM.

  StatsLog stats(toStdout          ? "bufferedoutput (stdout)"
                 : args.fsync_flag ? "bufferedoutput (fsync)"
                                   : "bufferedoutput (buffered)");

  // Untimed warm-up: the same writes for --warmup-seconds (the clock is read
  // once per MiB, starting at the end of the first MiB), then drain.
  if (args.warmup_seconds_arg > 0) {
    const uint64_t checkBytes = 1024 * 1024;
    uint64_t n = 0;
    uint64_t nextCheck = checkBytes;
    bool started = false;
    timespec w0, w1;
    io::CBufferedOutput o(fd, bufferK * 1024);
    while (true) {
      o.put(data.data(), writeBytes);
      n += writeBytes;
      if (n < nextCheck)
        continue;
      while (nextCheck <= n)
        nextCheck += checkBytes;
      clock_gettime(CLOCK_REALTIME, &w1);
      if (!started) {
        w0 = w1;
        started = true;
      } else if (hrDiff(w1, w0) >= args.warmup_seconds_arg * 1.0e9) {
        break;
      }
    }
  } // destructor drains the warm-up writes

  timespec tStart, tStop;
  clock_gettime(CLOCK_REALTIME, &tStart);
  for (long pass = 0; pass < nsamples; ++pass) {
    // Rewind/empty the file so every pass writes the same amount without the
    // file growing by --mbytes each pass (which could exhaust the disk).
    // A pipe has nothing to rewind.
    if (!toStdout) {
      if (ftruncate(fd, 0) < 0) {
        perror("bufferedoutperf: ftruncate");
        exit(EXIT_FAILURE);
      }
      if (lseek(fd, 0, SEEK_SET) == (off_t)-1) {
        perror("bufferedoutperf: lseek");
        exit(EXIT_FAILURE);
      }
    }

    uint64_t n = 0;
    uint64_t lastN = 0; // bytes at the last progress line
    uint64_t nextReport = progressBytes ? progressBytes : UINT64_MAX;
    timespec start, stop, last, now;
    clock_gettime(CLOCK_REALTIME, &start);
    last = start;
    {
      // Scope the outputter so its destructor flushes and drains the output
      // thread *inside* the timed region -- otherwise the clock would stop
      // before the asynchronous writes finish.
      io::CBufferedOutput o(fd, bufferK * 1024);
      while (n < nToWrite) {
        o.put(data.data(), writeBytes);
        n += writeBytes;
        if (n >= nextReport) { // progress line (off: never true)
          clock_gettime(CLOCK_REALTIME, &now);
          std::cerr << "bufferedoutperf: wrote " + std::to_string(n - lastN) +
                           " bytes in " + std::to_string(hrDiff(now, last)) +
                           "ns\n";
          last = now;
          lastN = n;
          while (nextReport <= n)
            nextReport += progressBytes;
        }
      }
    }
    if (args.fsync_flag) {
      // Force the data to the device so the rate reflects durable-write
      // throughput rather than just the page cache.
      if (fsync(fd) < 0) {
        perror("bufferedoutperf: fsync");
        exit(EXIT_FAILURE);
      }
    }
    clock_gettime(CLOCK_REALTIME, &stop);
    // The rest: last puts, drain, fsync.  Always printed (even 0 bytes, when
    // the pass is a multiple of N) so a pass's lines add up to its time.
    if (progressBytes)
      std::cerr << "bufferedoutperf: wrote " + std::to_string(n - lastN) +
                       " bytes in " + std::to_string(hrDiff(stop, last)) +
                       "ns\n";

    stats.add(n, hrDiff(stop, start)); // one sample per pass
  }
  clock_gettime(CLOCK_REALTIME, &tStop);
  close(fd);

  // One summary over all --nsamples passes (aggregate + per-pass mean/stdev),
  // matching the other tools' --logfile output.
  std::string logpath = args.logfile_given ? args.logfile_arg : "";
  stats.writeSummary(logpath, hrDiff(tStop, tStart) / 1.0e9);
}