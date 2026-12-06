#pragma once

#include "fission/core/Document.h"

#include <string>

namespace fission::io {

// The native .f540 design file: the parametric timeline as JSON (see docs/formats/f540.md).

// Serialises the document. Throws on features that cannot be saved.
std::string designToJson(const core::Document& document);
// Fills an empty document from saved text. Throws core::JsonError or std::runtime_error
// with a description of what is wrong.
void designFromJson(const std::string& text, core::Document& document);

void saveDesign(const core::Document& document, const std::string& path);
void loadDesign(const std::string& path, core::Document& document);

} // namespace fission::io
