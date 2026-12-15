#pragma once

#include "fission/features/ToolFeature.h"
#include "fission/kernel/Modify.h"

#include <string>

namespace fission::features {

class SketchFeature;

// Fusion's Hole, "from sketch": a hole at every (non-construction) point of a sketch,
// drilled into the material along the sketch plane's normal.
class HoleFeature : public ToolFeature {
public:
    enum class Kind {
        Simple,
        Counterbore,
        Countersink,
    };

    struct Params {
        std::string sketchId;
        Kind kind = Kind::Simple;
        double diameter = 5.0;
        double depth = 10.0;
        bool throughAll = false;
        double tipAngle = 118.0;
        double boreDiameter = 9.0;
        double boreDepth = 5.0;
        double sinkDiameter = 9.0;
        double sinkAngle = 90.0;
    };

    HoleFeature(std::string id, std::string name, Params params);

    [[nodiscard]] std::string typeName() const override { return "Hole"; }
    [[nodiscard]] const Params& params() const { return m_params; }
    void setParams(Params params) { m_params = std::move(params); }

    [[nodiscard]] kernel::Shape tool(const core::ComputeContext& context, const kernel::Shape& body) const override;
    [[nodiscard]] BodyOperation operation() const override { return BodyOperation::Cut; }

    // The hole positions a sketch offers (its points), and the tool for given params.
    static int pointCount(const SketchFeature& sketch);
    static kernel::Shape buildTool(const SketchFeature& sketch, const Params& params);

private:
    Params m_params;
};

} // namespace fission::features
