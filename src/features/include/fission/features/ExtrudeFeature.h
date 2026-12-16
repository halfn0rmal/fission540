#pragma once

#include "fission/features/ToolFeature.h"

#include "fission/kernel/Primitives.h"

#include <optional>
#include <string>
#include <vector>

namespace fission::features {

class SketchFeature;

// Sweeps sketch profiles along the sketch plane's normal.
class ExtrudeFeature : public ToolFeature {
public:
    // The direction (Fusion's "Direction").
    enum class Extent {
        OneSide,   // 0 .. distance (negative goes the other way)
        Symmetric, // -distance .. distance
        TwoSides,  // -distance2 .. distance
    };
    // How far the first side goes (Fusion's "Extent Type").
    enum class ExtentType {
        Distance, // `distance`
        ToObject, // up to a flat face of the body or a construction plane parallel to the sketch
        All,      // through everything (the sign of `distance` picks the way)
    };
    // Where a thin extrude's wall goes, from the profile's edges.
    enum class ThinSide {
        Inside,
        Outside,
        Center,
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
        ExtentType extentType = ExtentType::Distance;
        std::string toPlaneId;                  // To Object: a construction plane, or
        std::optional<kernel::Point3> toFace;   // a point on a flat face of the body
        double taper = 0.0;                     // degrees; negative narrows
        bool thin = false;
        double thickness = 2.0;
        ThinSide thinSide = ThinSide::Inside;
    };

    ExtrudeFeature(std::string id, std::string name, Params params);

    [[nodiscard]] std::string typeName() const override { return "Extrude"; }
    bool setNumber(const std::string& field, double value) override;

    [[nodiscard]] const Params& params() const { return m_params; }
    void setParams(Params params) { m_params = std::move(params); }

    // The solid the feature adds or removes, before combining with `body`. Used for
    // previews; throws on failure. `context` finds To Object's construction plane.
    static kernel::Shape buildTool(const SketchFeature& sketch, const Params& params, const kernel::Shape& body = {},
                                   const core::ComputeContext* context = nullptr);
    // The faces of the referenced profiles (each once); throws if one no longer exists.
    static std::vector<kernel::Shape> profileFaces(const SketchFeature& sketch, const std::vector<ProfileRef>& refs);

    [[nodiscard]] kernel::Shape tool(const core::ComputeContext& context, const kernel::Shape& body) const override;
    [[nodiscard]] BodyOperation operation() const override { return m_params.operation; }

private:
    Params m_params;
};

} // namespace fission::features
