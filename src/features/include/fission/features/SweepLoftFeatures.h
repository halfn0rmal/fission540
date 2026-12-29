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

// Fusion's Pipe: a round (optionally hollow) section swept along sketch curves.
class PipeFeature : public ToolFeature {
public:
    struct Params {
        std::string pathSketchId;
        int pathCurve = -1;
        double diameter = 5.0;
        double wall = 0.0; // > 0: hollow, with this thickness
        BodyOperation operation = BodyOperation::Join;
    };

    PipeFeature(std::string id, std::string name, Params params);

    [[nodiscard]] std::string typeName() const override { return "Pipe"; }
    bool setNumber(const std::string& field, double value) override;
    [[nodiscard]] const Params& params() const { return m_params; }
    void setParams(Params params) { m_params = std::move(params); }

    [[nodiscard]] kernel::Shape tool(const core::ComputeContext& context, const kernel::Shape& body) const override;
    [[nodiscard]] BodyOperation operation() const override { return m_params.operation; }

    static kernel::Shape buildTool(const Params& params,
                                   const std::function<const SketchFeature*(const std::string&)>& find);

private:
    Params m_params;
};

// Fusion's Coil: a spring wound around a sketch circle's axis, at the circle's diameter.
class CoilFeature : public ToolFeature {
public:
    struct Params {
        std::string sketchId;
        int circle = -1; // a circle (or arc) of the sketch
        double turns = 5.0;
        double height = 20.0; // along the sketch normal; negative goes the other way
        double section = 2.0; // diameter of the wire
        BodyOperation operation = BodyOperation::NewBody;
    };

    CoilFeature(std::string id, std::string name, Params params);

    [[nodiscard]] std::string typeName() const override { return "Coil"; }
    bool setNumber(const std::string& field, double value) override;
    [[nodiscard]] const Params& params() const { return m_params; }
    void setParams(Params params) { m_params = std::move(params); }

    [[nodiscard]] kernel::Shape tool(const core::ComputeContext& context, const kernel::Shape& body) const override;
    [[nodiscard]] BodyOperation operation() const override { return m_params.operation; }

    static kernel::Shape buildTool(const Params& params,
                                   const std::function<const SketchFeature*(const std::string&)>& find);

private:
    Params m_params;
};

// Fusion's Rib and Web: thin walls from open sketch curves, fitted to the body.
// Rib: from each curve, square to it in the sketch plane, until it meets the body; the
// thickness is across the sketch plane. Web: each curve thickened in the sketch plane and
// extruded `depth` along its normal, lines stretched at free ends to meet the body.
class RibFeature : public ToolFeature {
public:
    enum class Kind {
        Rib,
        Web,
    };
    struct Params {
        Kind kind = Kind::Rib;
        std::string sketchId;
        std::vector<int> curves; // geometries of the sketch
        double thickness = 2.0;
        bool symmetric = true; // Rib: centred on the sketch plane, else along its normal
        double depth = 10.0;   // Web: along the sketch normal; negative goes the other way
        BodyOperation operation = BodyOperation::Join;
    };

    RibFeature(std::string id, std::string name, Params params);

    [[nodiscard]] std::string typeName() const override { return m_params.kind == Kind::Web ? "Web" : "Rib"; }
    bool setNumber(const std::string& field, double value) override;
    [[nodiscard]] const Params& params() const { return m_params; }
    void setParams(Params params) { m_params = std::move(params); }

    [[nodiscard]] kernel::Shape tool(const core::ComputeContext& context, const kernel::Shape& body) const override;
    [[nodiscard]] BodyOperation operation() const override { return m_params.operation; }

    static kernel::Shape buildTool(const Params& params, const kernel::Shape& body,
                                   const std::function<const SketchFeature*(const std::string&)>& find);

private:
    Params m_params;
};

} // namespace fission::features
