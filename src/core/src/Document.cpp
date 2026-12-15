#include "fission/core/Document.h"

namespace fission::core {

void Document::recompute() {
    m_parameters.evaluateAll();
    m_body = m_timeline.recompute(&m_parameters);
}

std::string Document::nextFeatureId() { return "f" + std::to_string(m_nextId++); }

} // namespace fission::core
