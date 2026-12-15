#include "fission/kernel/Brep.h"

#include "fission/kernel/Error.h"
#include "fission/kernel/occt/Native.h"

#include <BRepBuilderAPI_Copy.hxx>
#include <BRepTools.hxx>
#include <TopExp.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopoDS_Shape.hxx>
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
    TopoDS_Shape copy = BRepBuilderAPI_Copy(occt::native(shape), true, false).Shape();
    TopTools_IndexedMapOfShape parts;
    TopExp::MapShapes(copy, parts);
    for (int i = 1; i <= parts.Extent(); ++i) {
        TopoDS_Shape part = parts(i);
        part.Checked(false);
    }
    copy.Checked(false);
    std::ostringstream out;
    BRepTools::Write(copy, out);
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
