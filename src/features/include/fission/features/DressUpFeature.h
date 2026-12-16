#pragma once

#include "fission/core/Feature.h"
#include "fission/kernel/Primitives.h"

#include <string>
#include <vector>

namespace fission::features {

// Features that change the existing body at picked edges or faces: Fillet, Chamfer and
// Shell. Edges and faces are remembered by a point on them (see kernel/Modify.h).
class DressUpFeature : public core::Feature {
public:
    enum class Kind {
        Fillet,  // edges, radius
        Chamfer, // edges, equal distance
        Shell,   // faces to remove, inside thickness
    };

    struct Params {
        Kind kind = Kind::Fillet;
        std::vector<kernel::Point3> refs; // edges (fillet, chamfer) or faces (shell)
        double size = 1.0;               // radius, distance or thickness (mm)
    };

    DressUpFeature(std::string id, std::string name, Params params);

    [[nodiscard]] std::string typeName() const override;
    bool setNumber(const std::string& field, double value) override;
    [[nodiscard]] const Params& params() const { return m_params; }
    void setParams(Params params) { m_params = std::move(params); }

    // The modified body; throws on failure.
    static kernel::Shape apply(const kernel::Shape& body, const Params& params);
    // The body's edges or faces the references point at; throws if one has gone.
    static std::vector<kernel::Shape> resolve(const kernel::Shape& body, const Params& params);

protected:
    kernel::Shape execute(const kernel::Shape& input, const core::ComputeContext& context) override;

private:
    Params m_params;
};

} // namespace fission::features
