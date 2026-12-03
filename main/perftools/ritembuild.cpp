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

/** @file  ritembuild.cpp
 *  @brief Shared ring-item construction for the ring-item generators.
 */
#include "ritembuild.h"

#include <DataFormat.h>
#include <stdint.h>

// The timestamp for the next item: advance the base, then add offset and
// jitter.
static uint64_t nextTimestamp(descriptor &desc) {
  desc.s_lastTimestamp += desc.s_tsdelta;
  uint64_t ts = desc.s_lastTimestamp + desc.s_tsoffset;
  if (desc.s_tsjitter) {
    uint64_t x = desc.s_rng; // xorshift64
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    desc.s_rng = x;
    ts += x % desc.s_tsjitter;
  }
  return ts;
}

// Builds the headers of as many whole ring items as fit; sets s_nBytes to the
// bytes built (payloads untouched).
void initRingItems(descriptor &desc, int dataSize, int sid) {
  uint8_t *p = static_cast<uint8_t *>(desc.s_pData);

  // Full size of a ring item:

  uint32_t rItemSize = sizeof(RingItemHeader) + sizeof(BodyHeader) + dataSize;
  int bytesLeft = desc.s_nBytes;
  int bytesBuilt = 0;

  while (bytesLeft >= rItemSize) {
    pRingItem pI = reinterpret_cast<pRingItem>(p);
    pI->s_header.s_size = rItemSize;
    pI->s_header.s_type = PHYSICS_EVENT;

    pBodyHeader pBh = &(pI->s_body.u_hasBodyHeader.s_bodyHeader);
    pBh->s_size = sizeof(BodyHeader);
    pBh->s_timestamp = nextTimestamp(desc);
    pBh->s_sourceId = sid;
    pBh->s_barrier = 0;

    p += rItemSize;
    bytesBuilt += rItemSize;
    bytesLeft -= rItemSize;
  }
  desc.s_nBytes = bytesBuilt;
}

// Updates only the timestamps in the ring item body headers in the buffer.
void updateTimestamps(descriptor &desc) {
  size_t bytesLeft = desc.s_nBytes;
  uint8_t *p = static_cast<uint8_t *>(desc.s_pData);

  while (bytesLeft) {
    pRingItem pI = reinterpret_cast<pRingItem>(p);

    pI->s_body.u_hasBodyHeader.s_bodyHeader.s_timestamp = nextTimestamp(desc);

    bytesLeft -= pI->s_header.s_size;
    p += pI->s_header.s_size;
  }
}
