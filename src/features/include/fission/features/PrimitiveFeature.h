#pragma once

#include "fission/core/Feature.h"
#include "fission/features/BodyOperation.h"
#include "fission/kernel/Primitives.h"

namespace fission::features {

// Fusion's Create > Box, Cylinder, Sphere and Torus, standing on a plane through `origin`
// with normal `up` (kernel::frameFor gives the plane's x and y).
//   Box       from its corner at `origin`: dx along x, dy along y, dz along `up`
//   Cylinder  base circle centred on `origin`, `diameter` wide, `height` along `up`
//   Sphere    centred on `origin`
//   Torus     centred on `origin`, ring `diameter` (through the tube's centre) around `up`,
//             tube `tubeDiameter`
class PrimitiveFeature : public core::Feature {
public:
    enum class Kind { Box, Cylinder, Sphere, Torus };

    struct Params {
        Kind kind = Kind::Box;
        double dx = 10.0;
        double dy = 10.0;
        double dz = 10.0;
        double diameter = 20.0;
        double height = 20.0;
        double tubeDiameter = 6.0;
        kernel::Point3 origin{};
        kernel::Vec3 up{0.0, 0.0, 1.0};
        BodyOperation operation = BodyOperation::Join;
    };

    PrimitiveFeature(std::string id, std::string name, Params params);

    [[nodiscard]] std::string typeName() const override { return kindName(m_params.kind); }
    bool setNumber(const std::string& field, double value) override;

    [[nodiscard]] const Params& params() const { return m_params; }
    void setParams(const Params& params) { m_params = params; }

    // The solid the parameters describe, before it is combined with the body.
    static kernel::Shape tool(const Params& params);
    static const char* kindName(Kind kind);

protected:
    kernel::Shape execute(const kernel::Shape& input, const core::ComputeContext& context) override;

private:
    Params m_params;
};

} // namespace fission::features
