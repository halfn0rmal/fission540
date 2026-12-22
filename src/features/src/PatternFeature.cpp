#include "fission/features/PatternFeature.h"

#include "fission/features/BodyFeatures.h"
#include "fission/features/ConstructionAxisFeature.h"
#include "fission/features/ToolFeature.h"
#include "fission/kernel/Compound.h"
#include "fission/kernel/Error.h"
#include "fission/kernel/Modify.h"

#include <cmath>
#include <numbers>

namespace fission::features {
namespace {

kernel::Vec3 unit(PatternFeature::Axis axis) {
    switch (axis) {
    case PatternFeature::Axis::X:
        return {1.0, 0.0, 0.0};
    case PatternFeature::Axis::Y:
        return {0.0, 1.0, 0.0};
    case PatternFeature::Axis::Z:
        return {0.0, 0.0, 1.0};
    }
    return {1.0, 0.0, 0.0};
}

kernel::Vec3 scaled(kernel::Vec3 v, double s) { return {v.x * s, v.y * s, v.z * s}; }

} // namespace

PatternFeature::PatternFeature(std::string id, std::string name, Params params)
    : core::Feature(std::move(id), std::move(name)), m_params(std::move(params)) {}

kernel::Shape PatternFeature::apply(const kernel::Shape& input, const Params& p, const core::ComputeContext& context) {
    const bool bodies = p.objects == Objects::Bodies;
    if (bodies ? p.bodies.empty() : p.features.empty()) {
        throw kernel::KernelError(bodies ? "No bodies selected to pattern" : "No features selected to pattern");
    }
    std::vector<const ToolFeature*> sources;
    for (const std::string& id : bodies ? std::vector<std::string>{} : p.features) {
        const auto* f = dynamic_cast<const ToolFeature*>(context.earlier(id));
        if (f == nullptr) {
            throw kernel::KernelError("A patterned feature is missing, suppressed or later in the timeline");
        }
        sources.push_back(f);
    }
    kernel::Point3 centre{};
    kernel::Vec3 turnAxis = unit(p.axis);
    if (p.kind == Kind::Circular && !p.axisFeatureId.empty()) {
        const auto* a = dynamic_cast<const ConstructionAxisFeature*>(context.earlier(p.axisFeatureId));
        if (a == nullptr || !a->axis()) {
            throw kernel::KernelError("Its axis is missing, suppressed or later in the timeline");
        }
        centre = a->axis()->origin;
        turnAxis = a->axis()->direction;
    }
    auto along = [&](PatternFeature::Axis axis, const std::string& featureId) {
        if (featureId.empty()) {
            return unit(axis);
        }
        const auto* a = dynamic_cast<const ConstructionAxisFeature*>(context.earlier(featureId));
        if (a == nullptr || !a->axis()) {
            throw kernel::KernelError("Its direction's axis is missing, suppressed or later in the timeline");
        }
        return a->axis()->direction;
    };
    const kernel::Vec3 d1 = p.kind == Kind::Rectangular ? along(p.direction1, p.direction1FeatureId) : kernel::Vec3{};
    const kernel::Vec3 d2 = p.kind == Kind::Rectangular ? along(p.direction2, p.direction2FeatureId) : kernel::Vec3{};
    // Copies of a shape at every place but the first.
    auto copiesOf = [&](const kernel::Shape& tool) {
        std::vector<kernel::Shape> copies;
        if (p.kind == Kind::Rectangular) {
            const int n1 = std::max(1, p.count1);
            const int n2 = std::max(1, p.count2);
            for (int i = 0; i < n1; ++i) {
                for (int j = 0; j < n2; ++j) {
                    if (i == 0 && j == 0) {
                        continue; // the original is already there
                    }
                    const kernel::Vec3 a = scaled(d1, p.spacing1 * i);
                    const kernel::Vec3 b = scaled(d2, p.spacing2 * j);
                    copies.push_back(kernel::translated(tool, {a.x + b.x, a.y + b.y, a.z + b.z}));
                }
            }
        } else {
            const int n = std::max(1, p.count);
            const bool full = std::abs(p.angle) >= 360.0 - 1e-9;
            const double step = (full ? p.angle / n : (n > 1 ? p.angle / (n - 1) : 0.0)) * std::numbers::pi / 180.0;
            for (int i = 1; i < n; ++i) {
                copies.push_back(kernel::rotated(tool, centre, turnAxis, step * i));
            }
        }
        return copies;
    };
    if (bodies) {
        const auto picked = resolveBodies(input, p.bodies);
        std::vector<kernel::Shape> out = kernel::solidsOf(input);
        for (int index : picked) {
            for (const kernel::Shape& copy : copiesOf(out[static_cast<std::size_t>(index)])) {
                out.push_back(copy);
            }
        }
        return out.size() == 1 ? out.front() : kernel::makeCompound(out);
    }
    kernel::Shape body = input;
    for (const ToolFeature* f : sources) {
        const std::vector<kernel::Shape> copies = copiesOf(f->tool(context, input));
        if (copies.empty()) {
            continue;
        }
        body = applyOperation(body, kernel::fuseAll(copies), f->operation());
    }
    return body;
}

kernel::Shape PatternFeature::execute(const kernel::Shape& input, const core::ComputeContext& context) {
    return apply(input, m_params, context);
}

bool PatternFeature::setNumber(const std::string& field, double value) {
    if (field == "Angle") {
        m_params.angle = value;
    } else if (field == "Spacing") {
        m_params.spacing1 = value;
    } else if (field == "Spacing 2") {
        m_params.spacing2 = value;
    } else {
        return false;
    }
    return true;
}

} // namespace fission::features
