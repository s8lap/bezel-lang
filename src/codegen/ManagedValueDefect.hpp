#pragma once

#include <string>

#include "support/SourceLocation.hpp"

namespace bezel {
class DiagnosticEngine;
}  // namespace bezel

namespace bezel::codegen {

// Reports a violated invariant of the managed values (#9543,
// LlvmBackend_ManagedValue.hpp). It is a defect of the compiler, never of the
// program. `where` is the statement being lowered, or `{}`.
void reportManagedValueDefect(DiagnosticEngine& diagnostics,
                              SourceLocation where, const std::string& what);

}  // namespace bezel::codegen
