/*
    This software is Copyright by the Board of Trustees of Michigan
    State University (c) Copyright 2017.

    You may use this software under the terms of the GNU public license
    (GPL).  The terms of this license are described at:

     http://www.gnu.org/licenses/gpl.txt

     Authors:
        Aaron Chester
        FRIB
        Michigan State University
        East Lansing, MI 48824-1321
*/

/** @file  StatsLog.h
 *  @brief Accumulate per-pass throughput measurements and write a test summary.
 */

#ifndef STATSLOG_H
#define STATSLOG_H

#include <cmath>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdint.h>
#include <string>

// Accumulates per-pass (bytes, nanoseconds) samples for a perftool and writes a
// summary when a test ends: the aggregate rate over the whole test
// (total bytes / total measured time), plus per-pass mean/min/max and the
// per-pass standard deviation (sample, n-1; undefined for a single sample).
class StatsLog {
private:
  std::string m_name;
  uint64_t m_samples;
  long double m_totalBytes;
  long double m_totalNs;
  long double m_sumRate;
  long double m_sumRateSq;
  double m_minRate;
  double m_maxRate;

public:
  StatsLog(const char *name)
      : m_name(name), m_samples(0), m_totalBytes(0.0L), m_totalNs(0.0L),
        m_sumRate(0.0L), m_sumRateSq(0.0L), m_minRate(0.0), m_maxRate(0.0) {}

  // Record one measurement pass.
  void add(uint64_t bytes, uint64_t ns) {
    double rate = ns ? double(bytes) / ns * 1.0e9 : 0.0;
    if (m_samples == 0) {
      m_minRate = m_maxRate = rate;
    } else {
      if (rate < m_minRate)
        m_minRate = rate;
      if (rate > m_maxRate)
        m_maxRate = rate;
    }
    m_samples++;
    m_totalBytes += bytes;
    m_totalNs += ns;
    m_sumRate += rate;
    m_sumRateSq += (long double)rate * rate;
  }

  uint64_t samples() const { return m_samples; }

  // Append the summary to 'path'. Nothing is written when 'path' is empty;
  // only a failure to open 'path' is reported (on stderr).
  void writeSummary(const std::string &path, double wallSeconds) const {
    double agg =
        (m_totalNs > 0) ? double(m_totalBytes / m_totalNs) * 1.0e9 : 0.0;
    double mean = m_samples ? double(m_sumRate / m_samples) : 0.0;

    bool haveStdev = (m_samples >= 2);
    double stdev = 0.0;
    if (haveStdev) {
      long double num =
          m_sumRateSq - (m_sumRate * m_sumRate) / (long double)m_samples;
      if (num < 0.0L)
        num = 0.0L; // guard against FP round-off
      stdev = std::sqrt((double)(num / (m_samples - 1)));
    }

    char when[64];
    time_t now = time(0);
    strftime(when, sizeof(when), "%Y-%m-%d %H:%M:%S", localtime(&now));

    std::ostringstream os;
    os << "==== " << m_name << " summary " << when << " ====\n";
    os << "  samples          : " << m_samples << "\n";
    os << std::fixed << std::setprecision(3);
    os << "  wall elapsed (s) : " << wallSeconds << "\n";
    os << "  total bytes      : " << uint64_t(m_totalBytes) << "\n";
    // Aggregate printed at high precision: it is the per-trial datum that the
    // repeat harness differences across runs for a mean +/- CI, so it must not
    // be quantization-limited (4 sig figs would swamp sub-percent effects).
    os << std::scientific << std::setprecision(6);
    os << "  aggregate        : " << agg << " bytes/sec (" << std::fixed
       << std::setprecision(2) << agg / (1024.0 * 1024.0) << " MiB/s)\n";
    os << std::scientific << std::setprecision(3);
    os << "  per-pass mean    : " << mean << " bytes/sec\n";
    os << "  per-pass min/max : " << m_minRate << " / " << m_maxRate
       << " bytes/sec\n";
    if (haveStdev) {
      os << "  per-pass stdev   : " << stdev << " bytes/sec";
      os << std::fixed << std::setprecision(2) << " ("
         << (mean > 0 ? stdev / mean * 100.0 : 0.0) << " % CV)\n";
    } else {
      os << "  per-pass stdev   : n/a (need >= 2 samples)\n";
    }

    if (!path.empty()) {
      std::ofstream f(path.c_str(), std::ios::app);
      if (f)
        f << os.str();
      else
        std::cerr << "** StatsLog: cannot open log file '" << path << "'\n";
    }
  }
};
#endif
