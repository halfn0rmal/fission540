#pragma once

#include "fission/core/Feature.h"
#include "fission/features/BodyOperation.h"
#include "fission/kernel/Planar.h"

#include <string>
#include <vector>

namespace fission::features {

// Bodies are referred to by a point on them, like edges and faces (see kernel/Modify.h).
// Resolves them to solid indices of `body`; throws if one has gone or none are given.
std::vector<int> resolveBodies(const kernel::Shape& body, const std::vector<kernel::Point3>& refs);

// Fusion's Move/Copy of bodies: a translation, then a turn about an axis through the middle
// of the moved bodies. With `copy` the originals stay where they were.
class MoveFeature : public core::Feature {
public:
    enum class Axis {
        X,
        Y,
        Z,
    };
    struct Params {
        std::vector<kernel::Point3> bodies;
        double dx = 0.0;
        double dy = 0.0;
        double dz = 0.0;
        Axis axis = Axis::Z;
        double angle = 0.0; // degrees
        bool copy = false;
    };

    MoveFeature(std::string id, std::string name, Params params);

    [[nodiscard]] std::string typeName() const override { return m_params.copy ? "Copy" : "Move"; }
    bool setNumber(const std::string& field, double value) override;
    [[nodiscard]] const Params& params() const { return m_params; }
    void setParams(Params params) { m_params = std::move(params); }

    static kernel::Shape apply(const kernel::Shape& body, const Params& params);

protected:
    kernel::Shape execute(const kernel::Shape& input, const core::ComputeContext& context) override;

private:
    Params m_params;
};

// Fusion's Mirror of bodies: reflected copies across a plane, kept as new bodies or joined
// to the bodies they were made from.
class MirrorFeature : public core::Feature {
public:
    struct Params {
        std::vector<kernel::Point3> bodies;
        std::string planeName = "YZ"; // for display: "XY", "XZ", "YZ", "Face" or a plane's name
        kernel::Plane plane = kernel::Plane::yz();
        bool join = true;
    };

    MirrorFeature(std::string id, std::string name, Params params);

    [[nodiscard]] std::string typeName() const override { return "Mirror"; }
    [[nodiscard]] const Params& params() const { return m_params; }
    void setParams(Params params) { m_params = std::move(params); }

    static kernel::Shape apply(const kernel::Shape& body, const Params& params);

protected:
    kernel::Shape execute(const kernel::Shape& input, const core::ComputeContext& context) override;

private:
    Params m_params;
};

// Fusion's Press Pull on faces (Offset Face): moves faces along their normals, the faces
// around them stretching to follow. Positive distances add material.
class PressPullFeature : public core::Feature {
public:
    struct Params {
        std::vector<kernel::Point3> faces;
        double distance = 5.0;
    };

    PressPullFeature(std::string id, std::string name, Params params);

    [[nodiscard]] std::string typeName() const override { return "Press Pull"; }
    bool setNumber(const std::string& field, double value) override;
    [[nodiscard]] const Params& params() const { return m_params; }
    void setParams(Params params) { m_params = std::move(params); }

    static kernel::Shape apply(const kernel::Shape& body, const Params& params);
    static std::vector<kernel::Shape> resolve(const kernel::Shape& body, const Params& params);

protected:
    kernel::Shape execute(const kernel::Shape& input, const core::ComputeContext& context) override;

private:
    Params m_params;
};

// Fusion's Thicken: faces of the body given a thickness, as new bodies or combined with the
// body. Positive thickness goes out of the body, negative into it.
class ThickenFeature : public core::Feature {
public:
    struct Params {
        std::vector<kernel::Point3> faces;
        double thickness = 2.0;
        bool symmetric = false;
        BodyOperation operation = BodyOperation::NewBody;
    };

    ThickenFeature(std::string id, std::string name, Params params);

    [[nodiscard]] std::string typeName() const override { return "Thicken"; }
    bool setNumber(const std::string& field, double value) override;
    [[nodiscard]] const Params& params() const { return m_params; }
    void setParams(Params params) { m_params = std::move(params); }

    // The thickened faces alone, and that combined with the body.
    static kernel::Shape tool(const kernel::Shape& body, const Params& params);
    static kernel::Shape apply(const kernel::Shape& body, const Params& params);

protected:
    kernel::Shape execute(const kernel::Shape& input, const core::ComputeContext& context) override;

private:
    Params m_params;
};

// Fusion's Draft: faces tilted by an angle for moulding, hinged where they meet the
// neutral plane, whose normal is the pull direction.
class DraftFeature : public core::Feature {
public:
    struct Params {
        std::vector<kernel::Point3> faces;
        std::string planeName = "XY";
        kernel::Plane plane = kernel::Plane::xy();
        double angle = 3.0; // degrees
    };

    DraftFeature(std::string id, std::string name, Params params);

    [[nodiscard]] std::string typeName() const override { return "Draft"; }
    bool setNumber(const std::string& field, double value) override;
    [[nodiscard]] const Params& params() const { return m_params; }
    void setParams(Params params) { m_params = std::move(params); }

    static kernel::Shape apply(const kernel::Shape& body, const Params& params);
    static std::vector<kernel::Shape> resolve(const kernel::Shape& body, const Params& params);

protected:
    kernel::Shape execute(const kernel::Shape& input, const core::ComputeContext& context) override;

private:
    Params m_params;
};

// Fusion's Thread (modeled): a metric 60 degree thread cut into a cylindrical face.
class ThreadFeature : public core::Feature {
public:
    struct Params {
        kernel::Point3 face;  // a point on the cylindrical face
        double pitch = 1.5;   // mm
        double length = 0.0;  // mm from the end nearest `face`; 0: the full length
    };

    ThreadFeature(std::string id, std::string name, Params params);

    [[nodiscard]] std::string typeName() const override { return "Thread"; }
    bool setNumber(const std::string& field, double value) override;
    [[nodiscard]] const Params& params() const { return m_params; }
    void setParams(Params params) { m_params = params; }

    static kernel::Shape apply(const kernel::Shape& body, const Params& params);

protected:
    kernel::Shape execute(const kernel::Shape& input, const core::ComputeContext& context) override;

private:
    Params m_params;
};

// Fusion's Combine: a target body joined with, cut by, or intersected with tool bodies.
class CombineFeature : public core::Feature {
public:
    enum class Operation {
        Join,
        Cut,
        Intersect,
    };
    struct Params {
        kernel::Point3 target;
        std::vector<kernel::Point3> tools;
        Operation operation = Operation::Join;
        bool keepTools = false;
    };

    CombineFeature(std::string id, std::string name, Params params);

    [[nodiscard]] std::string typeName() const override { return "Combine"; }
    [[nodiscard]] const Params& params() const { return m_params; }
    void setParams(Params params) { m_params = std::move(params); }

    static kernel::Shape apply(const kernel::Shape& body, const Params& params);

protected:
    kernel::Shape execute(const kernel::Shape& input, const core::ComputeContext& context) override;

private:
    Params m_params;
};

// Fusion's Split Body: bodies cut in two by a plane (an origin or construction plane, or a
// flat face's plane), each piece becoming a body.
class SplitBodyFeature : public core::Feature {
public:
    struct Params {
        std::vector<kernel::Point3> bodies;
        std::string planeName = "XY";
        kernel::Plane plane = kernel::Plane::xy();
    };

    SplitBodyFeature(std::string id, std::string name, Params params);

    [[nodiscard]] std::string typeName() const override { return "Split Body"; }
    [[nodiscard]] const Params& params() const { return m_params; }
    void setParams(Params params) { m_params = std::move(params); }

    static kernel::Shape apply(const kernel::Shape& body, const Params& params);

protected:
    kernel::Shape execute(const kernel::Shape& input, const core::ComputeContext& context) override;

private:
    Params m_params;
};

// Fusion's Scale: bodies scaled uniformly about the origin or their own middle.
class ScaleFeature : public core::Feature {
public:
    struct Params {
        std::vector<kernel::Point3> bodies;
        double factor = 2.0;
        bool aboutOrigin = false; // else about the middle of the bodies' bounding box
    };

    ScaleFeature(std::string id, std::string name, Params params);

    [[nodiscard]] std::string typeName() const override { return "Scale"; }
    bool setNumber(const std::string& field, double value) override;
    [[nodiscard]] const Params& params() const { return m_params; }
    void setParams(Params params) { m_params = std::move(params); }

    static kernel::Shape apply(const kernel::Shape& body, const Params& params);

protected:
    kernel::Shape execute(const kernel::Shape& input, const core::ComputeContext& context) override;

private:
    Params m_params;
};

} // namespace fission::features
