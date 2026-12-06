#include "fission/kernel/Brep.h"

#include "fission/kernel/Error.h"
#include "fission/kernel/occt/Native.h"

#include <BRepTools.hxx>
#include <BRep_Builder.hxx>
#include <Standard_Failure.hxx>

#include <sstream>

namespace fission::kernel {

std::string toBrep(const Shape& shape) {
    if (shape.isNull()) {
        return {};
    }
    std::ostringstream out;
    BRepTools::Write(occt::native(shape), out);
    return out.str();
}

Shape fromBrep(const std::string& text) {
    if (text.empty()) {
        return {};
    }
    try {
        std::istringstream in(text);
        TopoDS_Shape shape;
        BRep_Builder builder;
        BRepTools::Read(shape, in, builder);
        if (shape.IsNull()) {
            throw KernelError("BREP: no shape");
        }
        return occt::wrap(shape);
    } catch (const Standard_Failure& e) {
        throw KernelError(std::string("BREP: ") + e.GetMessageString());
    }
}

} // namespace fission::kernel
