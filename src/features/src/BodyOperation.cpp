#include "fission/features/BodyOperation.h"

#include "fission/kernel/Booleans.h"
#include "fission/kernel/Compound.h"
#include "fission/kernel/Error.h"
#include "fission/kernel/Planar.h"

namespace fission::features {

kernel::Shape applyOperation(const kernel::Shape& input, const kernel::Shape& tool, BodyOperation op) {
    if (input.isNull()) {
        if (op == BodyOperation::Cut || op == BodyOperation::Intersect) {
            throw kernel::KernelError("No body to cut or intersect");
        }
        return tool;
    }
    switch (op) {
    case BodyOperation::Join:
        return kernel::unifyFaces(kernel::fuse(input, tool));
    case BodyOperation::Cut:
        return kernel::unifyFaces(kernel::cut(input, tool));
    case BodyOperation::Intersect:
        return kernel::unifyFaces(kernel::common(input, tool));
    case BodyOperation::NewBody:
        return kernel::makeCompound({input, tool});
    }
    return input;
}

} // namespace fission::features
