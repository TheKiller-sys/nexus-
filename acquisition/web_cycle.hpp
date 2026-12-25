#pragma once

#include "acquisition/web_learner.hpp"

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace nexus {
class Nexus;
}

namespace nexus::storage {
class SqliteStore;
}

namespace nexus::acquisition {

/// Runs an acquisition cycle against the system: fetch -> extract -> teach.
///
/// It is deliberately single-threaded. NEXUS's AtomStore has no locking, so the
/// periodic mode is a blocking loop (CLI `web-loop`) or an explicit request
/// (HTTP `/v1/web/learn`): the caller never mutates the graph from two threads.
class WebCycle {
public:
    WebCycle(Nexus& nexus, storage::SqliteStore* store);

    /// Fetches every URL, extracts sentences and teaches each one. Documents
    /// whose content hash is already in SQLite are skipped (no re-learning).
    AcquisitionReport run(const std::vector<std::string>& urls,
                          std::size_t maxSentencesPerDocument = 40);

    /// Blocking periodic loop. Fetches, sleeps `intervalMinutes`, repeats until
    /// `stop` flips. Safe to run from the main thread of a CLI process.
    void run_periodic(const std::vector<std::string>& urls, int intervalMinutes,
                      std::atomic<bool>* stop, std::size_t maxSentencesPerDocument = 40);

    /// Whether pages with scripts are rendered before extracting text.
    /// On by default; disable it for sources that are known to be static.
    void set_render_js(bool enabled) noexcept { renderJs_ = enabled; }

private:
    Nexus& nexus_;
    storage::SqliteStore* store_;
    bool renderJs_{true};
};

}  // namespace nexus::acquisition
