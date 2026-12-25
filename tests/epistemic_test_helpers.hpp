#pragma once

#include "test_harness.hpp"

#include "core/types.hpp"
#include "epistemic/epistemic_state.hpp"
#include "epistemic/epistemic_store.hpp"
#include "epistemic/knowledge_version.hpp"
#include "epistemic/revision_record.hpp"
#include "epistemic/snapshot.hpp"

#include <string>
#include <vector>

namespace nexus::test::epistemic {

inline ConceptId make_anchor(std::uint64_t v) { return ConceptId{v}; }

inline Provenance prov_user() {
    return Provenance::user("epistemic test");
}

}  // namespace nexus::test::epistemic
