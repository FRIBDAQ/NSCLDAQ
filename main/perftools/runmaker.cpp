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

/** @file:  runmaker.cpp
 *  @brief: Create a run - a begin run followed by a stream of
 *          events.  This is basically ritemsource preceding its output
 *          with a begin run item, writing --mbytes MiB of events (rounded
 *          up to whole buffers) and then ending with an end run item.
 *
 *  Usage:
 *     runmaker --datasize=N --mbytes=M [--sid=S] [--tsinc=T] [--bufsize=B]
 *
 *  --datasize size of the ring item payload (stuff after body header).
 *  --mbytes   MiB of event data to generate (rounded up to whole buffers).
 *  --sid      source id given to the ring item body headers (default 0).
 *  --tsinc    timestamp increment between events (default 1).
 *  --bufsize  size in bytes of the ring-item buffer (default 1 MiB).
 */

#include <DataFormat.h>
#include <io.h>
#include <stdint.h>
#include <stdlib.h>
#include <unistd.h>
#include <iostream>
#include <time.h>
#include <string.h>
#include <vector>

#include "ritembuild.h"
#include "runmaker_cmdline.h"

//

int main(int argc, char** argv)
{
    gengetopt_args_info args;
    if (cmdline_parser(argc, argv, &args) != 0) {
        exit(EXIT_FAILURE);
    }
    int dataSize = args.datasize_arg;
    int mBytes   = args.mbytes_arg;
    int sid      = args.sid_arg;
    int tsDelta  = args.tsinc_arg;

    if ((dataSize <= 0) || (mBytes <= 0) || (sid < 0) || (tsDelta <= 0)) {
        std::cerr << "datasize, mbytes and tsinc must be > 0 and sid must be >= 0\n";
        exit(EXIT_FAILURE);
    }

    // set up the ring items.

    std::vector<uint8_t> buffer(args.bufsize_arg);
    descriptor desc = {buffer.size(), 0, tsDelta, buffer.data()};
    initRingItems(desc, dataSize, sid);
    if (desc.s_nBytes == 0) {
        std::cerr << "bufsize (" << args.bufsize_arg
                  << ") is too small to hold one ring item of datasize "
                  << dataSize << " (need >= "
                  << (sizeof(RingItemHeader) + sizeof(BodyHeader) + dataSize)
                  << " bytes)\n";
        exit(EXIT_FAILURE);
    }
    
    // Write the begin run.
    
    StateChangeItem bor;
    bor.s_header.s_size = sizeof(RingItemHeader) + sizeof(uint32_t) + sizeof(StateChangeItemBody);
    bor.s_header.s_type = BEGIN_RUN;
    bor.s_body.u_noBodyHeader.s_mbz = 0;
    pStateChangeItemBody pBody = &(bor.s_body.u_noBodyHeader.s_body);
    pBody->s_runNumber  = 0;
    pBody->s_timeOffset = 0;
    pBody->s_Timestamp = time(nullptr);
    pBody->s_offsetDivisor = 1;
    strcpy(pBody->s_title, "Test run");
    
    io::writeData(STDOUT_FILENO, &bor, bor.s_header.s_size);
    
    // write the data:
    
    uint64_t nWritten = 0;
    uint64_t nToWrite = (uint64_t)(mBytes) * 1024*1024;
    
    while(nWritten < nToWrite) {
        io::writeData(STDOUT_FILENO, buffer.data(), desc.s_nBytes);
        updateTimestamps(desc);
        nWritten +=  desc.s_nBytes;
    }
    
    // Write the end run.
    
    time_t now = time(nullptr);
    uint32_t offset = now - pBody->s_Timestamp;
    StateChangeItem eor;
    eor.s_header.s_size = sizeof(RingItemHeader) + sizeof(uint32_t) + sizeof(StateChangeItemBody);
    eor.s_header.s_type = END_RUN;
    eor.s_body.u_noBodyHeader.s_mbz = 0;
    pBody = &(eor.s_body.u_noBodyHeader.s_body);
    pBody->s_runNumber  = 0;
    pBody->s_timeOffset = offset;
    pBody->s_Timestamp = now;
    pBody->s_offsetDivisor = 1;
    strcpy(pBody->s_title, "Test run");
    
    io::writeData(STDOUT_FILENO, &eor, eor.s_header.s_size);
    
}