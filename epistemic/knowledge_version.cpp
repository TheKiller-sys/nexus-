#include "epistemic/knowledge_version.hpp"

namespace nexus::epistemic {

LineageAllocator& LineageAllocator::instance() {
    static LineageAllocator allocator;
    return allocator;
}

KnowledgeLineage LineageAllocator::next() {
    KnowledgeLineage l;
    l.value = counter_++;
    return l;
}

KnowledgeLineage new_lineage() {
    return LineageAllocator::instance().next();
}

}  // namespace nexus::epistemic
