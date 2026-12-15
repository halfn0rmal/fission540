#pragma once

#include "fission/features/ExtrudeFeature.h"
#include "fission/features/ToolFeature.h"

#include <functional>
#include <string>
#include <vector>

namespace fission::features {

class SketchFeature;

// A profile of a particular sketch, remembered by a point inside it.
struct SketchProfileRef {
    std::string sketchId;
    double u = 0.0;
    double v = 0.0;
};

// Fusion's Loft: a solid through two or more profiles, usually on parallel offset planes.
class LoftFeature : public ToolFeature {
public:
    struct Params {
        std::vector<SketchProfileRef> sections;
        bool ruled = false;
        BodyOperation operation = BodyOperation::Join;
    };

    LoftFeature(std::string id, std::string name, Params params);

    [[nodiscard]] std::string typeName() const override { return "Loft"; }
    [[nodiscard]] const Params& params() const { return m_params; }
    void setParams(Params params) { m_params = std::move(params); }

    [[nodiscard]] kernel::Shape tool(const core::ComputeContext& context, const kernel::Shape& body) const override;
    [[nodiscard]] BodyOperation operation() const override { return m_params.operation; }

    // For previews: sketches looked up by `find`. Throws on failure.
    static kernel::Shape buildTool(const Params& params,
                                   const std::function<const SketchFeature*(const std::string&)>& find);

private:
    Params m_params;
};

// Fusion's Sweep: a profile carried along a path of connected sketch curves.
class SweepFeature : public ToolFeature {
public:
    struct Params {
        SketchProfileRef profile;
        std::string pathSketchId;
        int pathCurve = -1; // a curve of the path sketch; the chain joined to it is the path
        BodyOperation operation = BodyOperation::Join;
    };

    SweepFeature(std::string id, std::string name, Params params);

    [[nodiscard]] std::string typeName() const override { return "Sweep"; }
    [[nodiscard]] const Params& params() const { return m_params; }
    void setParams(Params params) { m_params = std::move(params); }

    [[nodiscard]] kernel::Shape tool(const core::ComputeContext& context, const kernel::Shape& body) const override;
    [[nodiscard]] BodyOperation operation() const override { return m_params.operation; }

    static kernel::Shape buildTool(const Params& params,
                                   const std::function<const SketchFeature*(const std::string&)>& find);
    // The model edges of the path (for highlighting it).
    static std::vector<kernel::Shape> pathEdges(const SketchFeature& sketch, int curve);

private:
    Params m_params;
};

} // namespace fission::features
