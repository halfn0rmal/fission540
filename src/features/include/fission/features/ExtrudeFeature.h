#pragma once

#include "fission/features/ToolFeature.h"

#include <string>
#include <vector>

namespace fission::features {

class SketchFeature;

// Sweeps sketch profiles along the sketch plane's normal.
class ExtrudeFeature : public ToolFeature {
public:
    enum class Extent {
        OneSide,   // 0 .. distance (negative goes the other way)
        Symmetric, // -distance .. distance
        TwoSides,  // -distance2 .. distance
    };

    // A profile, remembered by a point inside it (sketch coordinates). The point picks the
    // same region again after the sketch is edited, as long as it stays inside it.
    struct ProfileRef {
        double u = 0.0;
        double v = 0.0;
    };

    struct Params {
        std::string sketchId;
        std::vector<ProfileRef> profiles;
        Extent extent = Extent::OneSide;
        double distance = 10.0;
        double distance2 = 10.0;
        BodyOperation operation = BodyOperation::Join;
    };

    ExtrudeFeature(std::string id, std::string name, Params params);

    [[nodiscard]] std::string typeName() const override { return "Extrude"; }

    [[nodiscard]] const Params& params() const { return m_params; }
    void setParams(Params params) { m_params = std::move(params); }

    // The solid the feature adds or removes, before combining with the body. Used for
    // previews; throws on failure.
    static kernel::Shape buildTool(const SketchFeature& sketch, const Params& params);
    // The faces of the referenced profiles (each once); throws if one no longer exists.
    static std::vector<kernel::Shape> profileFaces(const SketchFeature& sketch, const std::vector<ProfileRef>& refs);

    [[nodiscard]] kernel::Shape tool(const core::ComputeContext& context) const override;
    [[nodiscard]] BodyOperation operation() const override { return m_params.operation; }

private:
    Params m_params;
};

} // namespace fission::features
