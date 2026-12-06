#pragma once

#include "fission/core/Feature.h"
#include "fission/features/BodyOperation.h"
#include "fission/features/ExtrudeFeature.h"

#include <string>
#include <vector>

namespace fission::features {

class SketchFeature;

// Sweeps sketch profiles around an axis: a line of the same sketch, or an origin axis.
class RevolveFeature : public core::Feature {
public:
    enum class Axis {
        SketchLine, // the sketch's line geometry `axisLine`
        X,
        Y,
        Z,
    };

    struct Params {
        std::string sketchId;
        std::vector<ExtrudeFeature::ProfileRef> profiles;
        Axis axis = Axis::SketchLine;
        int axisLine = -1;
        double angle = 360.0; // degrees; negative turns the other way
        BodyOperation operation = BodyOperation::Join;
    };

    RevolveFeature(std::string id, std::string name, Params params);

    [[nodiscard]] std::string typeName() const override { return "Revolve"; }
    [[nodiscard]] const Params& params() const { return m_params; }
    void setParams(Params params) { m_params = std::move(params); }

    static kernel::Shape buildTool(const SketchFeature& sketch, const Params& params);

protected:
    kernel::Shape execute(const kernel::Shape& input, const core::ComputeContext& context) override;

private:
    Params m_params;
};

} // namespace fission::features
