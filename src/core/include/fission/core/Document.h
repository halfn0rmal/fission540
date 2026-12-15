#pragma once

#include "fission/core/Parameters.h"
#include "fission/core/Timeline.h"
#include "fission/kernel/Shape.h"

#include <string>

namespace fission::core {

class Document {
public:
    [[nodiscard]] Timeline& timeline() { return m_timeline; }
    [[nodiscard]] const Timeline& timeline() const { return m_timeline; }

    [[nodiscard]] const kernel::Shape& body() const { return m_body; }

    // User parameters; recompute() evaluates them before the timeline.
    [[nodiscard]] Parameters& parameters() { return m_parameters; }
    [[nodiscard]] const Parameters& parameters() const { return m_parameters; }

    void recompute();

    // Unique feature id within this document, e.g. "f3".
    [[nodiscard]] std::string nextFeatureId();
    // The counter behind nextFeatureId, kept in saved files.
    [[nodiscard]] int idCounter() const { return m_nextId; }
    void setIdCounter(int next) { m_nextId = next; }

private:
    Timeline m_timeline;
    Parameters m_parameters;
    kernel::Shape m_body;
    int m_nextId = 1;
};

} // namespace fission::core
