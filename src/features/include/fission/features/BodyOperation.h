#pragma once

#include "fission/kernel/Shape.h"

namespace fission::features {

// How a feature's new solid combines with the bodies built so far.
enum class BodyOperation {
    Join,
    Cut,
    Intersect,
    NewBody,
};

// Combines `tool` with `input` according to `op`. Join with nothing to join to gives the
// tool; Cut and Intersect need an existing body.
kernel::Shape applyOperation(const kernel::Shape& input, const kernel::Shape& tool, BodyOperation op);

} // namespace fission::features
