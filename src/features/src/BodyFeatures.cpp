#include "fission/features/BodyFeatures.h"

#include "fission/kernel/Booleans.h"
#include "fission/kernel/Compound.h"
#include "fission/kernel/Planar.h"
#include "fission/kernel/Error.h"
#include "fission/kernel/Modify.h"
#include "fission/kernel/Properties.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace fission::features {
namespace {

double tolerance(const kernel::Shape& body) { return 1e-4 + 1e-6 * kernel::boundingSize(body); }

kernel::Vec3 unit(MoveFeature::Axis axis) {
    switch (axis) {
    case MoveFeature::Axis::X:
        return {1.0, 0.0, 0.0};
    case MoveFeature::Axis::Y:
        return {0.0, 1.0, 0.0};
    case MoveFeature::Axis::Z:
        return {0.0, 0.0, 1.0};
    }
    return {0.0, 0.0, 1.0};
}

// Splits the body into the chosen solids and the rest.
void split(const kernel::Shape& body, const std::vector<kernel::Point3>& refs, std::vector<kernel::Shape>& chosen,
           std::vector<kernel::Shape>& rest) {
    const auto indices = resolveBodies(body, refs);
    const auto solids = kernel::solidsOf(body);
    for (std::size_t i = 0; i < solids.size(); ++i) {
        const bool picked = std::find(indices.begin(), indices.end(), static_cast<int>(i)) != indices.end();
        (picked ? chosen : rest).push_back(solids[i]);
    }
}

kernel::Shape combine(std::vector<kernel::Shape> shapes) {
    if (shapes.size() == 1) {
        return shapes.front();
    }
    return kernel::makeCompound(shapes);
}

} // namespace

std::vector<int> resolveBodies(const kernel::Shape& body, const std::vector<kernel::Point3>& refs) {
    if (body.isNull()) {
        throw kernel::KernelError("There is no body");
    }
    if (refs.empty()) {
        throw kernel::KernelError("No bodies selected");
    }
    std::vector<int> out;
    for (const kernel::Point3& p : refs) {
        const auto index = kernel::solidAt(body, p, tolerance(body));
        if (!index) {
            throw kernel::KernelError("A selected body no longer exists");
        }
        if (std::find(out.begin(), out.end(), *index) == out.end()) {
            out.push_back(*index);
        }
    }
    return out;
}

// --- Move / Copy ----------------------------------------------------------------------

MoveFeature::MoveFeature(std::string id, std::string name, Params params)
    : core::Feature(std::move(id), std::move(name)), m_params(std::move(params)) {}

kernel::Shape MoveFeature::apply(const kernel::Shape& body, const Params& p) {
    std::vector<kernel::Shape> chosen;
    std::vector<kernel::Shape> rest;
    split(body, p.bodies, chosen, rest);
    const kernel::Shape group = combine(chosen);
    const kernel::Point3 c = kernel::boxCentre(group);
    kernel::Shape moved = group;
    if (std::abs(p.angle) > 1e-12) {
        moved = kernel::rotated(moved, c, unit(p.axis), p.angle * std::numbers::pi / 180.0);
    }
    moved = kernel::translated(moved, {p.dx, p.dy, p.dz});
    std::vector<kernel::Shape> out = rest;
    if (p.copy) {
        out.insert(out.end(), chosen.begin(), chosen.end());
    }
    for (const kernel::Shape& s : kernel::solidsOf(moved)) {
        out.push_back(s);
    }
    return combine(out);
}

kernel::Shape MoveFeature::execute(const kernel::Shape& input, const core::ComputeContext& /*context*/) {
    return apply(input, m_params);
}

// --- Mirror ---------------------------------------------------------------------------

MirrorFeature::MirrorFeature(std::string id, std::string name, Params params)
    : core::Feature(std::move(id), std::move(name)), m_params(std::move(params)) {}

kernel::Shape MirrorFeature::apply(const kernel::Shape& body, const Params& p) {
    std::vector<kernel::Shape> chosen;
    std::vector<kernel::Shape> rest;
    split(body, p.bodies, chosen, rest);
    std::vector<kernel::Shape> out = rest;
    for (const kernel::Shape& s : chosen) {
        const kernel::Shape image = kernel::mirrored(s, p.plane.origin, p.plane.normal);
        if (p.join) {
            for (const kernel::Shape& piece : kernel::solidsOf(kernel::fuseAll({s, image}))) {
                out.push_back(piece);
            }
        } else {
            out.push_back(s);
            out.push_back(image);
        }
    }
    return combine(out);
}

kernel::Shape MirrorFeature::execute(const kernel::Shape& input, const core::ComputeContext& /*context*/) {
    return apply(input, m_params);
}

// --- Press Pull -----------------------------------------------------------------------

PressPullFeature::PressPullFeature(std::string id, std::string name, Params params)
    : core::Feature(std::move(id), std::move(name)), m_params(std::move(params)) {}

std::vector<kernel::Shape> PressPullFeature::resolve(const kernel::Shape& body, const Params& p) {
    if (body.isNull()) {
        throw kernel::KernelError("There is no body to modify");
    }
    if (p.faces.empty()) {
        throw kernel::KernelError("No faces selected");
    }
    std::vector<kernel::Shape> out;
    for (const kernel::Point3& point : p.faces) {
        const auto face = kernel::findFace(body, point, tolerance(body));
        if (!face) {
            throw kernel::KernelError("A selected face no longer exists");
        }
        if (std::none_of(out.begin(), out.end(), [&](const kernel::Shape& s) { return kernel::sameShape(s, *face); })) {
            out.push_back(*face);
        }
    }
    return out;
}

kernel::Shape PressPullFeature::apply(const kernel::Shape& body, const Params& p) {
    return kernel::offsetFaces(body, resolve(body, p), p.distance);
}

kernel::Shape PressPullFeature::execute(const kernel::Shape& input, const core::ComputeContext& /*context*/) {
    return apply(input, m_params);
}

// --- Thicken -------------------------------------------------------------------------

ThickenFeature::ThickenFeature(std::string id, std::string name, Params params)
    : core::Feature(std::move(id), std::move(name)), m_params(std::move(params)) {}

kernel::Shape ThickenFeature::tool(const kernel::Shape& body, const Params& p) {
    PressPullFeature::Params as;
    as.faces = p.faces;
    return kernel::thicken(PressPullFeature::resolve(body, as), p.thickness, p.symmetric);
}

kernel::Shape ThickenFeature::apply(const kernel::Shape& body, const Params& p) {
    return applyOperation(body, tool(body, p), p.operation);
}

kernel::Shape ThickenFeature::execute(const kernel::Shape& input, const core::ComputeContext& /*context*/) {
    return apply(input, m_params);
}

bool ThickenFeature::setNumber(const std::string& field, double value) {
    if (field == "Thickness") {
        m_params.thickness = value;
    } else {
        return false;
    }
    return true;
}

// --- Draft ----------------------------------------------------------------------------

DraftFeature::DraftFeature(std::string id, std::string name, Params params)
    : core::Feature(std::move(id), std::move(name)), m_params(std::move(params)) {}

std::vector<kernel::Shape> DraftFeature::resolve(const kernel::Shape& body, const Params& p) {
    PressPullFeature::Params as;
    as.faces = p.faces;
    return PressPullFeature::resolve(body, as);
}

kernel::Shape DraftFeature::apply(const kernel::Shape& body, const Params& p) {
    return kernel::draft(body, resolve(body, p), p.plane.origin, p.plane.normal, p.angle * std::numbers::pi / 180.0);
}

kernel::Shape DraftFeature::execute(const kernel::Shape& input, const core::ComputeContext& /*context*/) {
    return apply(input, m_params);
}

// --- Thread ---------------------------------------------------------------------------

ThreadFeature::ThreadFeature(std::string id, std::string name, Params params)
    : core::Feature(std::move(id), std::move(name)), m_params(params) {}

kernel::Shape ThreadFeature::apply(const kernel::Shape& body, const Params& p) {
    PressPullFeature::Params as;
    as.faces = {p.face};
    const auto faces = PressPullFeature::resolve(body, as);
    return kernel::thread(body, faces.front(), p.pitch, p.length, p.face);
}

kernel::Shape ThreadFeature::execute(const kernel::Shape& input, const core::ComputeContext& /*context*/) {
    return apply(input, m_params);
}

// --- Combine --------------------------------------------------------------------------

CombineFeature::CombineFeature(std::string id, std::string name, Params params)
    : core::Feature(std::move(id), std::move(name)), m_params(std::move(params)) {}

kernel::Shape CombineFeature::apply(const kernel::Shape& body, const Params& p) {
    const auto targetIndex = resolveBodies(body, {p.target}).front();
    const auto toolIndices = resolveBodies(body, p.tools);
    const auto solids = kernel::solidsOf(body);
    std::vector<kernel::Shape> tools;
    std::vector<kernel::Shape> out;
    for (std::size_t i = 0; i < solids.size(); ++i) {
        const int index = static_cast<int>(i);
        const bool isTool = std::find(toolIndices.begin(), toolIndices.end(), index) != toolIndices.end();
        if (index == targetIndex) {
            continue;
        }
        if (isTool) {
            tools.push_back(solids[i]);
            if (p.keepTools) {
                out.push_back(solids[i]);
            }
        } else {
            out.push_back(solids[i]);
        }
    }
    if (tools.empty()) {
        throw kernel::KernelError("Pick tool bodies other than the target");
    }
    kernel::Shape result = solids[static_cast<std::size_t>(targetIndex)];
    for (const kernel::Shape& t : tools) {
        switch (p.operation) {
        case Operation::Join:
            result = kernel::fuse(result, t);
            break;
        case Operation::Cut:
            result = kernel::cut(result, t);
            break;
        case Operation::Intersect:
            result = kernel::common(result, t);
            break;
        }
    }
    result = kernel::unifyFaces(result);
    for (const kernel::Shape& piece : kernel::solidsOf(result)) {
        out.push_back(piece);
    }
    if (out.empty()) {
        throw kernel::KernelError("Nothing is left");
    }
    return combine(out);
}

kernel::Shape CombineFeature::execute(const kernel::Shape& input, const core::ComputeContext& /*context*/) {
    return apply(input, m_params);
}

// --- Split Body -----------------------------------------------------------------------

SplitBodyFeature::SplitBodyFeature(std::string id, std::string name, Params params)
    : core::Feature(std::move(id), std::move(name)), m_params(std::move(params)) {}

kernel::Shape SplitBodyFeature::apply(const kernel::Shape& body, const Params& p) {
    std::vector<kernel::Shape> chosen;
    std::vector<kernel::Shape> rest;
    split(body, p.bodies, chosen, rest);
    std::vector<kernel::Shape> out = rest;
    bool cut = false;
    for (const kernel::Shape& s : chosen) {
        const auto pieces = kernel::splitByPlane(s, p.plane.origin, p.plane.normal);
        cut = cut || pieces.size() > 1;
        out.insert(out.end(), pieces.begin(), pieces.end());
    }
    if (!cut) {
        throw kernel::KernelError("The plane does not pass through the body");
    }
    return combine(out);
}

kernel::Shape SplitBodyFeature::execute(const kernel::Shape& input, const core::ComputeContext& /*context*/) {
    return apply(input, m_params);
}

// --- Scale ----------------------------------------------------------------------------

ScaleFeature::ScaleFeature(std::string id, std::string name, Params params)
    : core::Feature(std::move(id), std::move(name)), m_params(std::move(params)) {}

kernel::Shape ScaleFeature::apply(const kernel::Shape& body, const Params& p) {
    if (!(p.factor > 0.0)) {
        throw kernel::KernelError("The scale must be more than zero");
    }
    std::vector<kernel::Shape> chosen;
    std::vector<kernel::Shape> rest;
    split(body, p.bodies, chosen, rest);
    const kernel::Shape group = combine(chosen);
    const kernel::Point3 centre = p.aboutOrigin ? kernel::Point3{} : kernel::boxCentre(group);
    std::vector<kernel::Shape> out = rest;
    for (const kernel::Shape& s : kernel::solidsOf(kernel::scaled(group, centre, p.factor))) {
        out.push_back(s);
    }
    return combine(out);
}

kernel::Shape ScaleFeature::execute(const kernel::Shape& input, const core::ComputeContext& /*context*/) {
    return apply(input, m_params);
}

bool MoveFeature::setNumber(const std::string& field, double value) {
    if (field == "X distance") {
        m_params.dx = value;
    } else if (field == "Y distance") {
        m_params.dy = value;
    } else if (field == "Z distance") {
        m_params.dz = value;
    } else if (field == "Angle") {
        m_params.angle = value;
    } else {
        return false;
    }
    return true;
}

bool PressPullFeature::setNumber(const std::string& field, double value) {
    if (field == "Distance") {
        m_params.distance = value;
    } else {
        return false;
    }
    return true;
}

bool DraftFeature::setNumber(const std::string& field, double value) {
    if (field == "Angle") {
        m_params.angle = value;
    } else {
        return false;
    }
    return true;
}

bool ThreadFeature::setNumber(const std::string& field, double value) {
    if (field == "Pitch") {
        m_params.pitch = value;
    } else if (field == "Length") {
        m_params.length = value;
    } else {
        return false;
    }
    return true;
}

bool ScaleFeature::setNumber(const std::string& field, double value) {
    if (field == "Scale factor") {
        m_params.factor = value;
    } else {
        return false;
    }
    return true;
}

} // namespace fission::features
