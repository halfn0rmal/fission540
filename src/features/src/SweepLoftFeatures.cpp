#include "fission/features/SweepLoftFeatures.h"

#include "fission/features/SketchFeature.h"
#include "fission/kernel/Error.h"
#include "fission/kernel/Modify.h"
#include "fission/sketch/Shapes.h"

namespace fission::features {
namespace {

using Finder = std::function<const SketchFeature*(const std::string&)>;

kernel::Shape profileFace(const SketchProfileRef& ref, const Finder& find) {
    const SketchFeature* sketch = find(ref.sketchId);
    if (sketch == nullptr) {
        throw kernel::KernelError("A profile's sketch is missing, suppressed or later in the timeline");
    }
    return ExtrudeFeature::profileFaces(*sketch, {{ref.u, ref.v}}).front();
}

Finder finderFor(const core::ComputeContext& context) {
    return [&context](const std::string& id) { return dynamic_cast<const SketchFeature*>(context.earlier(id)); };
}

} // namespace

LoftFeature::LoftFeature(std::string id, std::string name, Params params)
    : ToolFeature(std::move(id), std::move(name)), m_params(std::move(params)) {}

kernel::Shape LoftFeature::buildTool(const Params& params, const Finder& find) {
    if (params.sections.size() < 2) {
        throw kernel::KernelError("Pick two or more profiles, in order");
    }
    std::vector<kernel::Shape> faces;
    for (const SketchProfileRef& ref : params.sections) {
        faces.push_back(profileFace(ref, find));
    }
    return kernel::loft(faces, params.ruled);
}

kernel::Shape LoftFeature::tool(const core::ComputeContext& context, const kernel::Shape& /*body*/) const {
    return buildTool(m_params, finderFor(context));
}

SweepFeature::SweepFeature(std::string id, std::string name, Params params)
    : ToolFeature(std::move(id), std::move(name)), m_params(std::move(params)) {}

std::vector<kernel::Shape> SweepFeature::pathEdges(const SketchFeature& sketch, int curve) {
    const auto& s = sketch.sketch();
    if (curve < 0 || curve >= s.geometryCount() || s.geometry(curve).type == sketch::GeomType::Point) {
        throw kernel::KernelError("Pick a sketch curve as the path");
    }
    std::vector<kernel::Shape> edges;
    for (int g : sketch::connectedChain(s, curve)) {
        edges.push_back(kernel::makeEdge(sketch.plane(), SketchFeature::toPlanarCurve(s.geometry(g))));
    }
    if (edges.empty()) {
        throw kernel::KernelError("That curve cannot be a path");
    }
    return edges;
}

kernel::Shape SweepFeature::buildTool(const Params& params, const Finder& find) {
    const SketchFeature* pathSketch = find(params.pathSketchId);
    if (pathSketch == nullptr) {
        throw kernel::KernelError("Pick a path");
    }
    return kernel::sweep(profileFace(params.profile, find), pathEdges(*pathSketch, params.pathCurve));
}

kernel::Shape SweepFeature::tool(const core::ComputeContext& context, const kernel::Shape& /*body*/) const {
    return buildTool(m_params, finderFor(context));
}

PipeFeature::PipeFeature(std::string id, std::string name, Params params)
    : ToolFeature(std::move(id), std::move(name)), m_params(std::move(params)) {}

kernel::Shape PipeFeature::buildTool(const Params& params, const Finder& find) {
    const SketchFeature* sketch = find(params.pathSketchId);
    if (sketch == nullptr) {
        throw kernel::KernelError("Pick a path");
    }
    return kernel::pipe(SweepFeature::pathEdges(*sketch, params.pathCurve), params.diameter, params.wall);
}

kernel::Shape PipeFeature::tool(const core::ComputeContext& context, const kernel::Shape& /*body*/) const {
    return buildTool(m_params, finderFor(context));
}

CoilFeature::CoilFeature(std::string id, std::string name, Params params)
    : ToolFeature(std::move(id), std::move(name)), m_params(std::move(params)) {}

kernel::Shape CoilFeature::buildTool(const Params& params, const Finder& find) {
    const SketchFeature* sketch = find(params.sketchId);
    if (sketch == nullptr) {
        throw kernel::KernelError("Pick a circle of a sketch");
    }
    const auto& s = sketch->sketch();
    if (params.circle < 0 || params.circle >= s.geometryCount() ||
        (s.geometry(params.circle).type != sketch::GeomType::Circle &&
         s.geometry(params.circle).type != sketch::GeomType::Arc)) {
        throw kernel::KernelError("Pick a circle of a sketch");
    }
    const sketch::Geometry& g = s.geometry(params.circle);
    kernel::Vec3 axis = sketch->plane().normal;
    double height = params.height;
    if (height < 0.0) {
        axis = {-axis.x, -axis.y, -axis.z};
        height = -height;
    }
    return kernel::coil(sketch->plane().toWorld(g.c.x, g.c.y), axis, g.radius(), height, params.turns, params.section);
}

kernel::Shape CoilFeature::tool(const core::ComputeContext& context, const kernel::Shape& /*body*/) const {
    return buildTool(m_params, finderFor(context));
}

bool PipeFeature::setNumber(const std::string& field, double value) {
    if (field == "Section size") {
        m_params.diameter = value;
    } else if (field == "Section thickness") {
        m_params.wall = value;
    } else {
        return false;
    }
    return true;
}

bool CoilFeature::setNumber(const std::string& field, double value) {
    if (field == "Revolutions") {
        m_params.turns = value;
    } else if (field == "Height") {
        m_params.height = value;
    } else if (field == "Section size") {
        m_params.section = value;
    } else {
        return false;
    }
    return true;
}

RibFeature::RibFeature(std::string id, std::string name, Params params)
    : ToolFeature(std::move(id), std::move(name)), m_params(std::move(params)) {}

kernel::Shape RibFeature::buildTool(const Params& params, const kernel::Shape& body, const Finder& find) {
    const SketchFeature* sketch = find(params.sketchId);
    if (sketch == nullptr || params.curves.empty()) {
        throw kernel::KernelError("Pick open sketch curves");
    }
    const auto& s = sketch->sketch();
    std::vector<kernel::PlanarCurve> curves;
    for (int g : params.curves) {
        if (g < 0 || g >= s.geometryCount() || (s.geometry(g).type != sketch::GeomType::Line &&
                                                 s.geometry(g).type != sketch::GeomType::Arc)) {
            throw kernel::KernelError("Ribs and webs are drawn from lines and arcs");
        }
        curves.push_back(SketchFeature::toPlanarCurve(s.geometry(g)));
    }
    if (params.kind == Kind::Web) {
        return kernel::web(body, sketch->plane(), curves, params.thickness, params.depth);
    }
    std::vector<kernel::Shape> ribs;
    for (const kernel::PlanarCurve& c : curves) {
        ribs.push_back(kernel::rib(body, sketch->plane(), c, params.thickness, params.symmetric));
    }
    return kernel::fuseAll(ribs);
}

kernel::Shape RibFeature::tool(const core::ComputeContext& context, const kernel::Shape& body) const {
    return buildTool(m_params, body, finderFor(context));
}

bool RibFeature::setNumber(const std::string& field, double value) {
    if (field == "Thickness") {
        m_params.thickness = value;
    } else if (field == "Depth") {
        m_params.depth = value;
    } else {
        return false;
    }
    return true;
}

} // namespace fission::features
