#pragma once

#include "fission/kernel/Shape.h"

#include <string>

namespace fission::kernel {

// OCCT's text BREP format, for storing fixed geometry (imported bodies) in design files.
std::string toBrep(const Shape& shape);
Shape fromBrep(const std::string& text);

} // namespace fission::kernel
