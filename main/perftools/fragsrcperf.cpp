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

/** @file  fragsrcperf.cpp
 *  @brief Measure performance of ring fragment source.
 *  @details
 *  We'll pose as an event builder for a ring fragment source.
 *  -  We won't advertise with the port manager.
 *  -  Messages from the ring fragment source are a ClientMessageHeader -- a
 *     uint32_t body size and a uint32_t message type -- followed by that many
 *     body bytes (see CEventOrderClient / the orderer's ConnectionManager.tcl).
 *  -  All messages must be acknowledged with an "OK\n" string.
 *  -  The first message is the CONNECT message; we drop it.
 *  -  The remaining messages carry fragments; we measure their body bytes/sec.
 *  -  The body is the whole fragment-message payload (EVB fragment headers and
 *     ring items); we don't subtract per-fragment header overhead.
 *
 * Usage:
 *    fragsrcperf --port=PORT {--blocks=N | --bytes=N} [--nsamples=N] \
 *                [--warmup-seconds=S] \
 *                [--meter-host=HOST] [--meter-port=PORT]
 *                [--logfile=FILE] [--verbose]
 *      --port    - the port on which we accept a connection from the
 *                  ring fragment source (we emulate an event builder).
 *      --blocks  - number of blocks of data we receive from the source
 *                  per measurement pass (must be > 1).
 *      --bytes   - instead of --blocks: body bytes per measurement pass.  A
 *                  pass reads whole blocks and ends with the block that
 *                  reaches this count, so passes can differ in size by up
 *                  to one block.  Use it when the block size is not known
 *                  in advance (it depends on the source's input rate).
 *                  Exactly one of --blocks and --bytes.
 *      --nsamples - number of measurement passes to run.
 *      --warmup-seconds - untimed seconds of whole messages read after the
 *                  first data block (default 0).  The start-up transient is a
 *                  time, not a pass count, so this keeps it out of the
 *                  summary whatever the pass size or rate.
 *      --meter-host, --meter-port - meter server connection (omit --meter-host
 *                  to disable the meter GUI).
 *      --logfile - (optional) file the summary is appended to.
 *      --verbose - print each pass's measurement to stderr (off by default).
 */

#include <iostream>
#include <memory>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <sys/socket.h>
#include <time.h>
#include <vector>

#include <CSocket.h>
#include <Exception.h>

#include "MeterApi.h"
#include "StatsLog.h"
#include "fragsrcperf_cmdline.h"
#include "utils.h"

/**
 * readAll
 *    CSocket::Read performs a single read(2) and may return a short count, so
 *    loop until all nBytes have been transferred.  Propagates the
 *    CTCPConnectionLost that CSocket::Read throws if the peer closes.
 *
 * @param pSocket - connected socket to read from.
 * @param buf     - destination buffer (at least nBytes long).
 * @param nBytes  - number of bytes to read.
 */
static void readAll(CSocket *pSocket, void *buf, size_t nBytes) {
  uint8_t *p = static_cast<uint8_t *>(buf);
  for (size_t got = 0; got < nBytes;) {
    got += pSocket->Read(p + got, nBytes - got);
  }
}

/**
 * readBlock
 *    Read one message from the ring fragment source and return its body size.
 *    The orderer protocol is a ClientMessageHeader (uint32 body size, uint32
 *    message type) followed by that many body bytes.  We drain the body without
 *    interpreting it and acknowledge the message with "OK\n".
 *
 * @param pSocket - socket connected to the ring fragment source.
 * @return size_t - number of body bytes in the message.
 * @note Message layout (see CEventOrderClient / ConnectionManager.tcl):
 *  -  uint32_t body size
 *  -  uint32_t message type (CONNECT / FRAGMENTS / DISCONNECT)
 *  -  body-size body bytes
 */
static size_t readBlock(CSocket *pSocket) {
  // ClientMessageHeader: body size then message type (we don't act on the
  // type):
  uint32_t header[2];
  readAll(pSocket, header, sizeof(header));
  uint32_t bodySize = header[0];

  // Drain the body:
  std::vector<uint8_t> body(bodySize);
  readAll(pSocket, body.data(), bodySize);

  // Acknowledge the message:
  const char *pReply = "OK\n";
  pSocket->Write(pReply, strlen(pReply));

  return bodySize;
}

/**
 * acceptConnection
 *    Accept a single connection on our listen port.
 *  @param port - stringified port number.
 *  @return CSocket* - socket connected to the peer.
 *  @note after the first connection is accepted the listen socket is closed, so
 *        later connection requests get ECONNREFUSED.
 */
static CSocket *acceptConnection(std::string port) {
  CSocket listener;
  // Allow rebinding the port while a previous run's connection is still in
  // TIME_WAIT (back-to-back runs on the same port):
  int one = 1;
  setsockopt(listener.getSocketFd(), SOL_SOCKET, SO_REUSEADDR, &one,
             sizeof(one));
  listener.Bind(port);
  listener.Listen(1);
  std::string client;

  CSocket *pConnection = listener.Accept(client);

  std::cerr << "Accepted connection from " << client << std::endl;

  return pConnection;
}

/**
 * timeBlocks
 *   Read 'blocks' blocks of data, or whole blocks until at least 'minBytes'
 *   body bytes, from the ring fragment source and do the timing.
 *
 *   @param pSock - pointer to the socket from which to read data.
 *   @param blocks - number of blocks to read (used when minBytes is 0).
 *   @param minBytes - if > 0, read blocks until at least this many bytes.
 *   @param verbose - print this pass's measurement to stderr.
 *   @param outBytes - (out) body bytes read in this measurement.
 *   @param outNs - (out) nanoseconds the measurement took.
 *   @return double - the measured rate in bytes/sec.
 */
static double timeBlocks(CSocket *pSock, ssize_t blocks, uint64_t minBytes,
                         bool verbose, uint64_t &outBytes, uint64_t &outNs) {
  timespec start, stop;
  clock_gettime(CLOCK_REALTIME, &start);
  size_t bytes = 0;
  if (minBytes > 0) {
    while (bytes < minBytes) {
      bytes += readBlock(pSock);
    }
  } else {
    for (int i = 0; i < blocks; i++) {
      bytes += readBlock(pSock);
    }
  }
  clock_gettime(CLOCK_REALTIME, &stop);
  uint64_t nsdiff = hrDiff(stop, start);

  double rate = double(bytes) / nsdiff * 1.0e9;

  if (verbose)
    std::cerr << bytes << " read in " << nsdiff << "ns -> " << rate
              << " bytes/sec\n";
  outBytes = bytes;
  outNs = nsdiff;

  return rate;
}

/**
 * main
 *   Entry point
 *   - Accept a connection (we do not advertise with the port manager)
 *   - Drop the connection data block on the floor.
 *   - Time the performance of successive block-count blocks of data.
 *
 *  See file level comments for usage.
 */
int main(int argc, char **argv) {
  gengetopt_args_info args;
  if (cmdline_parser(argc, argv, &args) != 0)
    exit(EXIT_FAILURE);

  if (args.blocks_given == args.bytes_given) {
    std::cerr << "give exactly one of --blocks and --bytes\n";
    exit(EXIT_FAILURE);
  }
  if (args.blocks_given && args.blocks_arg <= 1) {
    std::cerr << "blocks must be > 1\n";
    exit(EXIT_FAILURE);
  }
  if (args.bytes_given && args.bytes_arg <= 0) {
    std::cerr << "bytes must be > 0\n";
    exit(EXIT_FAILURE);
  }
  if (args.warmup_seconds_arg < 0) {
    std::cerr << "warmup-seconds must be >= 0\n";
    exit(EXIT_FAILURE);
  }
  uint64_t minBytes = args.bytes_given ? (uint64_t)args.bytes_arg : 0;
  std::string strPort = std::to_string(args.port_arg);
  std::string logpath = args.logfile_given ? args.logfile_arg : "";
  try {
    std::unique_ptr<Meter> pMeter;
    if (args.meter_host_given)
      pMeter.reset(new Meter(args.meter_host_arg, args.meter_port_arg,
                             "ringfragsrc", 1.0, 1.0e9, true));

    CSocket *pSock = acceptConnection(strPort);

    readBlock(pSock);
    std::cerr << "Got connection block\n";

    // Since the time to start the run is in human times,
    // don't start timing until after we get the first data block.

    readBlock(pSock);
    std::cerr << "Got the first data block\n";

    // Untimed warm-up by time: whole messages until warmup-seconds have
    // passed (the start-up transient is a time, not a pass count).
    timespec w0, w1;
    clock_gettime(CLOCK_REALTIME, &w0);
    do {
      clock_gettime(CLOCK_REALTIME, &w1);
      if (hrDiff(w1, w0) >= args.warmup_seconds_arg * 1.0e9)
        break;
      readBlock(pSock);
    } while (true);

    StatsLog stats("ringfragsrc");
    timespec tStart, tNow;
    clock_gettime(CLOCK_REALTIME, &tStart);
    for (long i = 0; i < args.nsamples_arg; ++i) {
      uint64_t bytes, ns;
      double rate = timeBlocks(pSock, args.blocks_arg, minBytes,
                               args.verbose_flag, bytes, ns);
      if (pMeter)
        pMeter->set(rate);
      stats.add(bytes, ns);
    }
    clock_gettime(CLOCK_REALTIME, &tNow);
    double elapsed = hrDiff(tNow, tStart) / 1.0e9;
    stats.writeSummary(logpath, elapsed);

  } catch (CException &e) {
    std::cerr << e.ReasonText() << std::endl;
    exit(EXIT_FAILURE);
  }
}
