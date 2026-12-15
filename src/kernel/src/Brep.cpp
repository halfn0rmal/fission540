#include "fission/kernel/Brep.h"

#include "fission/kernel/Error.h"
#include "fission/kernel/occt/Native.h"

#include <BRepBuilderAPI_Copy.hxx>
#include <BRepTools.hxx>
#include <BRep_Builder.hxx>
#include <Standard_Failure.hxx>

#include <sstream>

namespace fission::kernel {

std::string toBrep(const Shape& shape) {
    if (shape.isNull()) {
        return {};
    }
    // Write a fresh copy: OCCT keeps bookkeeping flags on shapes (e.g. "checked" once a
    // check has looked at them) and older versions write them, which would make the same
    // shape save differently depending on what was done with it.
    std::ostringstream out;
    BRepTools::Write(BRepBuilderAPI_Copy(occt::native(shape), true, false).Shape(), out);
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
