#pragma once

#include "fission/features/ExtrudeFeature.h"
#include "fission/features/ToolFeature.h"
#include "fission/kernel/Modify.h"

#include <optional>
#include <string>
#include <vector>

namespace fission::features {

class SketchFeature;

// Sweeps sketch profiles around an axis: a line of the same sketch, or an origin axis.
class RevolveFeature : public ToolFeature {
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
        // A construction axis to turn about instead (overrides `axis` when set).
        std::string axisFeatureId;
        double angle = 360.0; // degrees; negative turns the other way
        BodyOperation operation = BodyOperation::Join;
    };

    RevolveFeature(std::string id, std::string name, Params params);

    [[nodiscard]] std::string typeName() const override { return "Revolve"; }
    bool setNumber(const std::string& field, double value) override;
    [[nodiscard]] const Params& params() const { return m_params; }
    void setParams(Params params) { m_params = std::move(params); }

    // `axis` is the construction axis's line, when the params name one.
    static kernel::Shape buildTool(const SketchFeature& sketch, const Params& params,
                                   const std::optional<kernel::Line3>& axis = std::nullopt);

    [[nodiscard]] kernel::Shape tool(const core::ComputeContext& context, const kernel::Shape& body) const override;
    [[nodiscard]] BodyOperation operation() const override { return m_params.operation; }

private:
    Params m_params;
};

} // namespace fission::features
