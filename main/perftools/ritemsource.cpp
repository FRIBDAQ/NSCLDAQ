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

/** @file:  ritemsource.cpp
 *  @brief: Makes a stream of ring items to stdout.
 *  @details
 *  Creates a stream of ring items with body headers.  The body headers
 *  have incrementing timestamps, and a fixed sourceid:
 *  The items are output to stdout.
 *
 *  Usage:
 *     ritemsource --datasize=N [--sid=S] [--tsinc=T] [--bufsize=B]
 *
 *  --datasize size of the ring item payload (stuff after body  header).
 *  --sid      source id given to the ring item body headers (default 0).
 *  --tsinc    timestamp increment between events (default 1).
 *  --bufsize  size in bytes of the ring-item buffer (default 1 MiB).
 *
 * @note  ring items are created in a buffer whose size is set by --bufsize
 *        (default 1 MiB) which is written to stdout.
 * @note  Ring item payloads are zero-filled (the buffer is a std::vector).
 * @note  Between passes, only the timestamps are adjusted.
 * @note  All items are PHYSICS_EVENT items.
 */

#include <iostream>
#include <stdlib.h>
#include <unistd.h>
#include <vector>

#include <DataFormat.h>
#include <io.h>

#include "ritembuild.h"
#include "ritemsource_cmdline.h"

int main(int argc, char **argv) {
  gengetopt_args_info args;
  if (cmdline_parser(argc, argv, &args) != 0) {
    exit(EXIT_FAILURE);
  }

  int dataSize = args.datasize_arg;
  int sid = args.sid_arg;
  int tsInc = args.tsinc_arg;

  // datasize and tsinc must be > 0 and sid must be >= 0:

  if ((dataSize <= 0) || (sid < 0) || (tsInc <= 0)) {
    std::cerr << "datasize and tsinc must be > 0 and sid must be >= 0\n";
    exit(EXIT_FAILURE);
  }

  std::vector<uint8_t> buffer(args.bufsize_arg);
  descriptor desc = {buffer.size(), 0, tsInc, buffer.data()};
  initRingItems(desc, dataSize, sid);
  if (desc.s_nBytes == 0) {
    std::cerr << "bufsize (" << args.bufsize_arg
              << ") is too small to hold one ring item of datasize " << dataSize
              << " (need >= "
              << (sizeof(RingItemHeader) + sizeof(BodyHeader) + dataSize)
              << " bytes)\n";
    exit(EXIT_FAILURE);
  }

  while (1) {
    io::writeData(STDOUT_FILENO, buffer.data(), desc.s_nBytes);
    updateTimestamps(desc);
  }
}
