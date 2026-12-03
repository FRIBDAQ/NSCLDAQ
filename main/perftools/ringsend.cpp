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

/** @file:  ringsend.cpp
 *  @brief: Produce a stream of ring items directly into a ring buffer.
 */
/**
 *  The ring analog of pipesend / socksend: builds PHYSICS_EVENT ring items
 *  (the same construction as ritemsource) and put()s them straight into a ring
 *  buffer -- there is no pipe in the path -- so rdoperf can measure the ring
 *  input rate on its own, with pipe performance characterized separately.
 *
 *  Usage:
 *     ringsend --ring=NAME --datasize=N [--rate=MBPS] [--create]
 *              [--ring-mbytes=M] [--sid=S] [--tsinc=T] [--tsoffset=O]
 *              [--tsjitter=J] [--bufsize=B]
 *
 *  --ring        name of the ring buffer to produce into (required).
 *  --datasize    size of each ring item payload in bytes (required).
 *  --rate        target rate in 10^6 bytes/s (MB/s) of total ring data
 *                (header included);
 *                omit to produce at full speed.
 *  --create      (re)create the ring before producing; if a ring by that name
 *                already exists it is removed and remade.
 *  --ring-mbytes ring data-segment size in MiB used with --create (default 8).
 *  --sid         source id in the ring item body headers (default 0).
 *  --tsinc       timestamp increment between events (default 1).
 *  --tsoffset    constant added to every timestamp (default 0), e.g. a
 *                per-source skew.
 *  --tsjitter    add a uniform random 0..J-1 ticks to each timestamp
 *                (default 0 = none; J <= tsinc keeps timestamps strictly
 *                increasing).  Seeded from --sid, so runs repeat.
 *  --bufsize     bytes built and put() into the ring per write (default 1 MiB).
 *
 * @note  Ring item payloads are zero-filled (the buffer is a std::vector);
 *        between puts only the timestamps are adjusted.  All items are
 *        PHYSICS_EVENT items.
 * @note  --rate paces on the bytes actually put per buffer, so the reported
 *        rate matches what a monitor (rdoperf) sees on the ring.
 */
#include <CRingBuffer.h>
#include <DataFormat.h>
#include <Exception.h>

#include <iostream>
#include <memory>
#include <stdint.h>
#include <stdlib.h>
#include <time.h>
#include <vector>

#include "ringsend_cmdline.h"
#include "ritembuild.h"

// Advance an absolute CLOCK_MONOTONIC deadline by ns nanoseconds.
static void addNs(timespec &t, double ns) {
  t.tv_nsec += static_cast<long>(ns);
  t.tv_sec += t.tv_nsec / 1000000000L;
  t.tv_nsec %= 1000000000L;
}

int main(int argc, char **argv) {
  gengetopt_args_info args;
  if (cmdline_parser(argc, argv, &args) != 0)
    exit(EXIT_FAILURE);

  int dataSize = args.datasize_arg;
  int sid = args.sid_arg;
  int tsInc = args.tsinc_arg;

  // datasize and tsinc must be > 0 and sid must be >= 0:

  if ((dataSize <= 0) || (sid < 0) || (tsInc <= 0)) {
    std::cerr << "datasize and tsinc must be > 0 and sid must be >= 0\n";
    exit(EXIT_FAILURE);
  }
  if ((args.tsoffset_arg < 0) || (args.tsjitter_arg < 0) ||
      (args.tsjitter_arg > tsInc)) {
    std::cerr << "tsoffset must be >= 0 and tsjitter must be 0..tsinc\n";
    exit(EXIT_FAILURE);
  }

  try {
    // Attach as the ring's producer, (re)creating the ring first if asked.
    std::unique_ptr<CRingBuffer> pRing;
    if (args.create_flag) {
      if (args.ring_mbytes_arg <= 0) {
        std::cerr << "ring-mbytes must be > 0\n";
        exit(EXIT_FAILURE);
      }
      if (CRingBuffer::isRing(args.ring_arg))
        CRingBuffer::remove(args.ring_arg);
      pRing.reset(CRingBuffer::createAndProduce(
          args.ring_arg,
          static_cast<size_t>(args.ring_mbytes_arg) * 1024 * 1024));
    } else {
      pRing.reset(new CRingBuffer(args.ring_arg, CRingBuffer::producer));
    }

    // Build one buffer full of ring items; timestamps are bumped between puts.
    std::vector<uint8_t> buffer(args.bufsize_arg);
    descriptor desc = {buffer.size(), 0, tsInc, buffer.data()};
    desc.s_tsoffset = static_cast<uint64_t>(args.tsoffset_arg);
    desc.s_tsjitter = static_cast<uint32_t>(args.tsjitter_arg);
    desc.s_rng = 0x9E3779B97F4A7C15ULL * (static_cast<uint64_t>(sid) + 1);
    initRingItems(desc, dataSize, sid);
    if (desc.s_nBytes == 0) {
      std::cerr << "bufsize (" << args.bufsize_arg
                << ") is too small to hold one ring item of datasize "
                << dataSize << " (need >= "
                << (sizeof(RingItemHeader) + sizeof(BodyHeader) + dataSize)
                << " bytes)\n";
      exit(EXIT_FAILURE);
    }

    // Optional rate limit: --rate is total ring MB/s (headers included), paced
    // on the bytes actually put per buffer.
    bool throttle = args.rate_given && (args.rate_arg > 0.0);
    double nsPerBuf =
        throttle ? (double)desc.s_nBytes / (args.rate_arg * 1.0e6) * 1.0e9
                 : 0.0;
    timespec next;
    clock_gettime(CLOCK_MONOTONIC, &next);

    while (1) {
      pRing->put(buffer.data(), desc.s_nBytes);
      updateTimestamps(desc);
      if (throttle) {
        addNs(next, nsPerBuf);
        timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        // If we've fallen behind the target rate, don't accumulate lag.
        if ((now.tv_sec > next.tv_sec) ||
            (now.tv_sec == next.tv_sec && now.tv_nsec > next.tv_nsec))
          next = now;
        clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL);
      }
    }
  } catch (CException &e) {
    std::cerr << "** ERROR ** " << e.ReasonText() << std::endl;
    exit(EXIT_FAILURE);
  }
}
