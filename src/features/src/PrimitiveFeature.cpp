#include "fission/features/PrimitiveFeature.h"

namespace fission::features {

PrimitiveFeature::PrimitiveFeature(std::string id, std::string name, Params params)
    : core::Feature(std::move(id), std::move(name)), m_params(params) {}

kernel::Shape PrimitiveFeature::tool(const Params& p) {
    switch (p.kind) {
    case Kind::Box:
        return kernel::makeBox(p.dx, p.dy, p.dz, p.origin, p.up);
    case Kind::Cylinder:
        return kernel::makeCylinder(p.origin, p.up, p.diameter / 2.0, p.height);
    case Kind::Sphere:
        return kernel::makeSphere(p.origin, p.diameter / 2.0);
    case Kind::Torus:
        return kernel::makeTorus(p.origin, p.up, p.diameter / 2.0, p.tubeDiameter / 2.0);
    }
    return {};
}

const char* PrimitiveFeature::kindName(Kind kind) {
    switch (kind) {
    case Kind::Box:
        return "Box";
    case Kind::Cylinder:
        return "Cylinder";
    case Kind::Sphere:
        return "Sphere";
    case Kind::Torus:
        return "Torus";
    }
    return "Box";
}

bool PrimitiveFeature::setNumber(const std::string& field, double value) {
    Params& p = m_params;
    if (field == "Length") {
        p.dx = value;
    } else if (field == "Width") {
        p.dy = value;
    } else if (field == "Height") {
        (p.kind == Kind::Box ? p.dz : p.height) = value;
    } else if (field == "Diameter") {
        p.diameter = value;
    } else if (field == "Tube diameter") {
        p.tubeDiameter = value;
    } else if (field == "X") {
        p.origin.x = value;
    } else if (field == "Y") {
        p.origin.y = value;
    } else if (field == "Z") {
        p.origin.z = value;
    } else {
        return false;
    }
    return true;
}

kernel::Shape PrimitiveFeature::execute(const kernel::Shape& input, const core::ComputeContext& /*context*/) {
    return applyOperation(input, tool(m_params), m_params.operation);
}

} // namespace fission::features
