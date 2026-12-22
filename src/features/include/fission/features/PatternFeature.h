#pragma once

#include "fission/core/Feature.h"
#include "fission/kernel/Planar.h"

#include <string>
#include <vector>

namespace fission::features {

// Fusion's Rectangular and Circular Pattern. Of features: repeats what earlier Extrude,
// Revolve or Hole features add or remove, combining each copy the way the feature did. Of
// bodies: copies of the chosen bodies, each a new body.
class PatternFeature : public core::Feature {
public:
    enum class Kind {
        Rectangular,
        Circular,
    };
    enum class Axis {
        X,
        Y,
        Z,
    };

    enum class Objects {
        Features,
        Bodies,
    };

    struct Params {
        Kind kind = Kind::Rectangular;
        Objects objects = Objects::Features;
        std::vector<std::string> features;
        std::vector<kernel::Point3> bodies; // a point on each patterned body
        // Rectangular: count along each direction, spacing between copies (negative flips).
        Axis direction1 = Axis::X;
        int count1 = 3;
        double spacing1 = 10.0;
        Axis direction2 = Axis::Y;
        // Construction axes to go along instead of direction1 / direction2, when set.
        std::string direction1FeatureId;
        std::string direction2FeatureId;
        int count2 = 1;
        double spacing2 = 10.0;
        // Circular: around an origin axis, `count` copies over `angle` degrees (360: a full,
        // evenly spaced turn; less: the first and last copies span the angle).
        Axis axis = Axis::Z;
        std::string axisFeatureId; // a construction axis instead of `axis`, when set
        int count = 6;
        double angle = 360.0;
    };

    PatternFeature(std::string id, std::string name, Params params);

    [[nodiscard]] std::string typeName() const override {
        return m_params.kind == Kind::Circular ? "Circular Pattern" : "Rectangular Pattern";
    }
    bool setNumber(const std::string& field, double value) override;
    [[nodiscard]] const Params& params() const { return m_params; }
    void setParams(Params params) { m_params = std::move(params); }

    static kernel::Shape apply(const kernel::Shape& input, const Params& params, const core::ComputeContext& context);

protected:
    kernel::Shape execute(const kernel::Shape& input, const core::ComputeContext& context) override;

private:
    Params m_params;
};

} // namespace fission::features
