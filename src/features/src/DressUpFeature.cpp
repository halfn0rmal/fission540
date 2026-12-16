#include "fission/features/DressUpFeature.h"

#include "fission/kernel/Error.h"
#include "fission/kernel/Modify.h"
#include "fission/kernel/Properties.h"

namespace fission::features {

DressUpFeature::DressUpFeature(std::string id, std::string name, Params params)
    : core::Feature(std::move(id), std::move(name)), m_params(std::move(params)) {}

std::string DressUpFeature::typeName() const {
    switch (m_params.kind) {
    case Kind::Fillet:
        return "Fillet";
    case Kind::Chamfer:
        return "Chamfer";
    case Kind::Shell:
        return "Shell";
    }
    return "Fillet";
}

std::vector<kernel::Shape> DressUpFeature::resolve(const kernel::Shape& body, const Params& params) {
    if (body.isNull()) {
        throw kernel::KernelError("There is no body to modify");
    }
    // References are points on the edge or face; allow a little drift from upstream edits.
    const double tolerance = 1e-4 + 1e-6 * kernel::boundingSize(body);
    std::vector<kernel::Shape> out;
    for (const kernel::Point3& p : params.refs) {
        const auto found = params.kind == Kind::Shell ? kernel::findFace(body, p, tolerance)
                                                      : kernel::findEdge(body, p, tolerance);
        if (!found) {
            throw kernel::KernelError(params.kind == Kind::Shell ? "A selected face no longer exists"
                                                                 : "A selected edge no longer exists");
        }
        bool duplicate = false;
        for (const kernel::Shape& s : out) {
            duplicate = duplicate || kernel::sameShape(s, *found);
        }
        if (!duplicate) {
            out.push_back(*found);
        }
    }
    return out;
}

kernel::Shape DressUpFeature::apply(const kernel::Shape& body, const Params& params) {
    const auto shapes = resolve(body, params);
    switch (params.kind) {
    case Kind::Fillet:
        return kernel::fillet(body, shapes, params.size);
    case Kind::Chamfer:
        return kernel::chamfer(body, shapes, params.size);
    case Kind::Shell:
        return kernel::shell(body, shapes, params.size);
    }
    return body;
}

kernel::Shape DressUpFeature::execute(const kernel::Shape& input, const core::ComputeContext& /*context*/) {
    return apply(input, m_params);
}

bool DressUpFeature::setNumber(const std::string& field, double value) {
    if (field == "Radius") {
        m_params.size = value;
    } else if (field == "Distance") {
        m_params.size = value;
    } else if (field == "Thickness") {
        m_params.size = value;
    } else if (field == "Inside thickness") {
        m_params.size = value;
    } else {
        return false;
    }
    return true;
}

} // namespace fission::features
