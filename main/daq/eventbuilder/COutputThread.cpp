 /**

#    This software is Copyright by the Board of Trustees of Michigan
#    State University (c) Copyright 2013.
#
#    You may use this software under the terms of the GNU public license
#    (GPL).  The terms of this license are described at:
#
#     http://www.gnu.org/licenses/gpl.txt
#
#    Author:
#            Ron Fox
#            NSCL
#            Michigan State University
#            East Lansing, MI 48824-1321

##
# @file   COutputThread.h
# @brief  Implements COutputThread - see the header for description/rationale.
# @author <fox@nscl.msu.edu>
*/

#include "COutputThread.h"
#include <stdexcept>
#include <algorithm>
#include <iostream>

using namespace ufmt;

/**
 * Constructor
 *   For now this is null, just setting the thread name in the base class
 *   constructor.
 */
COutputThread::COutputThread() :
Thread(*(new std::string("OutputThread"))),
m_nInflightCount(0)
{
    
}

/**
 * destructor
 *   Null just giving the base class a chance to run:
 */
COutputThread::~COutputThread() {}


/*---------------------------------------------------------------------------
 * Thread entry point.
 */
void
COutputThread::run()
{
    while (1) {
        auto pFrags = getFragments();
        m_nInflightCount -= (pFrags->size());
        {
            CriticalSection c(m_observerGuard);
            for (auto p = m_observers.begin(); p != m_observers.end(); p++) {
                CFragmentHandler::Observer* pO = *p;
                (*pO)(*pFrags);
            }
        }
        m_freeQueue.queue(pFrags); // TEST: A/B 3: queue for main thread to free.
    }
}
/*---------------------------------------------------------------------------
 * Methods called by other threads:
 */

/**
 *  addObserver
 *     Add a new observer to the end of the list
 *
 *  @param o - pointer to an objecte derived from CFragmentHandler::Observer.
 */
void
COutputThread::addObserver(CFragmentHandler::Observer* o)
{
    CriticalSection c(m_observerGuard);
    m_observers.push_back(o);
    
}
/**
 *  removeObserver
 *    Remove exsting observer from the list:
 *
 *  @param o - observer to remove.,
 *  @throw std::invalid_argument if o is not an observer.
 */
void
COutputThread::removeObserver(CFragmentHandler::Observer* o)
{
    CriticalSection c(m_observerGuard);
    auto p = std::find(m_observers.begin(), m_observers.end(), o);
    if (p == m_observers.end()) {
        throw std::invalid_argument("COutputThread::removeObserber - observer does not exist");
    }
    m_observers.erase(p);
}

/**
 * queueFragments
 *    Queue a vector of fragments to the thread.  The run() method will notice
 *    these eventually, invoke the observers on them and clean up.
 *
 *  @param pFrags - pointer to a vector of fragment pointers we queue for
 *                  processing.
 */
void
COutputThread::queueFragments(EvbFragments* pFrags)
{
    m_nInflightCount += pFrags->size();
    m_inputQueue.queue(pFrags);
}
/**
 * getInflightCount
 *    Return the number of fragments in the queue.
 *
 * @return size_t
 */
size_t
COutputThread::getInflightCount() const
{
    return m_nInflightCount;
}
/**
 * freeReturnedFragments
 *    Free the batches the run() method has finished with.  Must be called
 *    from the thread that allocates fragments, so the fragment pool is
 *    only touched by one thread.
 */
void
COutputThread::freeReturnedFragments()
{
    auto batches = m_freeQueue.getAll();
    for (auto p = batches.begin(); p != batches.end(); p++) {
        freeFragments(*p);
    }
}

/*----------------------------------------------------------------------------
 * private utilities
 */

/**
 * getFragments
 *    Return the next set of fragments that were queued for processing by our
 *    observers.
 * @return std::vector<EVB::pFragment>*
 */
EvbFragments*
COutputThread::getFragments()
{
    auto pFragmentList = m_inputQueue.get();
    
   
    return pFragmentList;        // result is a ref dynamically created so this is ok.
    
    
}
/**
 * freeFragments
 *    Releases storage associated with a set of fragments
 *
 * @param frags - pointer to a fragment vector
 * @note  There are two strong assumptions made by this method:
 *        *  The fragments are all dynamically allocated.
 *        *  The vector itself was dynamically allocated:
 */
void
COutputThread::freeFragments(EvbFragments* frags)
{
    auto& fs(*frags);
    // free storage associated with each fragment.
    
    for (auto p = fs.begin(); p != fs.end(); p++) {
        EVB::pFragment frag = p->second;
        freeFragment(frag);
    }
    // and now the vector itself:
    
    delete frags;
}
