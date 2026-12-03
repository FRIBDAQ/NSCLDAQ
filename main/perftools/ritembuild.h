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

/** @file  ritembuild.h
 *  @brief Shared ring-item construction for the ring-item generators.
 *  @details
 *   Builds a block full of fixed-size PHYSICS_EVENT ring items with body
 *   headers, and lets the timestamps be bumped between passes without
 *   rebuilding.  Used by ritemsource (items -> stdout), runmaker (a run of
 *   items -> stdout) and ringsend (items -> ring buffer) so they cannot
 *   drift in item format.
 */
#ifndef RITEMBUILD_H
#define RITEMBUILD_H

#include <cstddef>
#include <cstdint>

// Item k (k = 1, 2, ...) gets timestamp k * s_tsdelta + s_tsoffset (+ a
// uniform random 0..s_tsjitter-1 when s_tsjitter > 0).  Fields after s_pData default to 0
// in a brace initializer, so callers that list only the first four get
// plain 1, 2, 3, ... * s_tsdelta timestamps.  With s_tsjitter <= s_tsdelta
// the timestamps stay strictly increasing.
struct descriptor {
  size_t   s_nBytes;         // Used bytes in the data block.
  uint64_t s_lastTimestamp;  // Prior timestamp, before offset and jitter.
  int      s_tsdelta;        // Timestamp delta.
  void    *s_pData;          // Pointer to the data block.
  uint64_t s_tsoffset;       // Constant added to every timestamp.
  uint32_t s_tsjitter;       // Jitter range in ticks; 0 = none.
  uint64_t s_rng;            // xorshift64 state for the jitter (nonzero).
};

// Fill the block with as many fixed-size ring items as fit; sets s_nBytes to
// the bytes actually built.
void initRingItems(descriptor &desc, int dataSize, int sid);

// Bump only the timestamps of the items already built in the block.
void updateTimestamps(descriptor &desc);

#endif
