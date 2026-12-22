#include "codegen/ManagedValueDefect.hpp"

#include "support/Diagnostic.hpp"

namespace bezel::codegen {

void reportManagedValueDefect(DiagnosticEngine& diagnostics,
                              SourceLocation where, const std::string& what) {
    diagnostics.report(
        Severity::Error, where,
        "internal: managed-value invariant violated: " + what + " (#9543)");
}

}  // namespace bezel::codegen
