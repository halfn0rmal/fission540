#include "fission/features/ConstructionAxisFeature.h"

#include <cmath>
#include <stdexcept>

namespace fission::features {

ConstructionAxisFeature::ConstructionAxisFeature(std::string id, std::string name, Params params)
    : core::Feature(std::move(id), std::move(name)), m_params(std::move(params)) {}

std::optional<kernel::Line3> ConstructionAxisFeature::resolve(const kernel::Shape& body, const Params& p) {
    constexpr double tolerance = 1e-4;
    switch (p.kind) {
    case Kind::Cylinder: {
        if (p.points.empty()) {
            return std::nullopt;
        }
        const auto face = kernel::findFace(body, p.points[0], tolerance);
        return face ? kernel::axisOfFace(*face) : std::nullopt;
    }
    case Kind::Edge: {
        if (p.points.empty()) {
            return std::nullopt;
        }
        const auto edge = kernel::findEdge(body, p.points[0], tolerance);
        return edge ? kernel::lineOfEdge(*edge) : std::nullopt;
    }
    case Kind::TwoPoints: {
        if (p.points.size() < 2) {
            return std::nullopt;
        }
        const kernel::Point3 a = p.points[0];
        const kernel::Point3 b = p.points[1];
        const kernel::Vec3 d{b.x - a.x, b.y - a.y, b.z - a.z};
        const double l = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
        if (l < 1e-9) {
            return std::nullopt;
        }
        return kernel::Line3{a, {d.x / l, d.y / l, d.z / l}};
    }
    }
    return std::nullopt;
}

const char* ConstructionAxisFeature::kindName(Kind kind) {
    switch (kind) {
    case Kind::Cylinder:
        return "Axis Through Cylinder";
    case Kind::TwoPoints:
        return "Axis Through Two Points";
    case Kind::Edge:
        return "Axis Through Edge";
    }
    return "Axis";
}

kernel::Shape ConstructionAxisFeature::execute(const kernel::Shape& input, const core::ComputeContext& /*context*/) {
    m_axis = resolve(input, m_params);
    if (!m_axis) {
        throw std::runtime_error(std::string(kindName(m_params.kind)) + ": its face, edge or points are gone");
    }
    return input;
}

} // namespace fission::features
