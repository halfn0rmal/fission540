#pragma once

#include "fission/core/Feature.h"
#include "fission/features/BodyOperation.h"

namespace fission::features {

// A feature that makes one solid (its tool) and combines it with the body: Extrude,
// Revolve, Hole. Patterns repeat the tool; previews show it.
class ToolFeature : public core::Feature {
public:
    using core::Feature::Feature;

    // Throws on failure.
    [[nodiscard]] virtual kernel::Shape tool(const core::ComputeContext& context) const = 0;
    [[nodiscard]] virtual BodyOperation operation() const = 0;

protected:
    kernel::Shape execute(const kernel::Shape& input, const core::ComputeContext& context) override {
        return applyOperation(input, tool(context), operation());
    }
};

} // namespace fission::features
