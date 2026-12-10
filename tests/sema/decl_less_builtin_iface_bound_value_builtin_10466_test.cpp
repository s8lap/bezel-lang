// Regression for #10466: a STDLIB VALUE BUILTIN (`TimeSpan`) is admitted at a
// `where T: IDisposable` bound, where a plain record at the same bound is
// REFUSED (§9.7, §14.2, v0.361).
//
// THE RULE
// ========
// spec §9.7 (v0.361) *Records and disposal* (docs/Bezel_Language_Spec.md):
//
//   "Records cannot have destructors, `owned` fields, or implement
//    `IDisposable` — directly or through an interface extending it,
//    `IAsyncDisposable` among them."
//
// spec §14.2 (v0.361) *Interface conformance*:
//
//   "`where T: IFoo` admits exactly the substitutions for which T conforms to
//    `IFoo` per the rule above."
//
// The STDLIB VALUE BUILTINS are RECORDS — stdlib §2.5 (`TimeSpan`), §2.6
// (`Guid`), §6.1 (`CancellationToken`), §9.8 (`Range<T>`), §10.0
// (`IntPtr`/`UIntPtr`), §4.14/§4.15 (the span family) — so they conform to
// `IDisposable` and to nothing in its family, exactly as a plain record does.
//
// THE DEFECT
// ==========
// The naming site's disposal-family rule (src/sema/TypeResolution_Checks.cpp,
// the `arg->declaration->kind == Record || Enum` arm in
// `Resolver::checkOneConstraint`) reaches a USER record — it reads
// `arg->declaration` — and the stdlib value builtin reaches the naming site in
// the DECLARATION-LESS shape (`declaration == nullptr`), so it was MISSED.
// The same-shaped rule at the call site (src/sema/ExprTypecheck_Calls.cpp)
// reads `argDecl` for the same reason and missed it too.
//
// MEASURED on the base r30-c1 (588101359), with the issue's own repro:
//
//   `Repo<TimeSpan>`  at `where T: IDisposable`  ACCEPTED (no diagnostic)
//   `Repo<PlainRec>`  at `where T: IDisposable`  REFUSED
//
// so two candidates that cannot implement `IDisposable` got OPPOSITE verdicts.
//
// THE FIX
// =======
// `candidateConformsToDeclLessBuiltinIface` (sema/TypeBoundConformance.hpp) —
// the SHARED §14.2 predicate the type NAMING site
// (`Resolver::checkOneConstraint`, src/sema/TypeResolution_Checks.cpp) and the
// type-argument CALL site (`ExprTC::checkMethodGenericConstraints`,
// src/sema/ExprTypecheck_Calls.cpp) read, so the two cannot drift. Its
// stdlib-value-builtin arm reads the STANDARD LIBRARY's own declaration
// (stdlib §9.8 for `Range<T>: IEnumerable<T>`, stdlib §2.18 for the temporal
// types' intrinsic `IFormattable`) and §9.7 for the disposal family.
//
// THE ADMITTING TWINS
// ===================
// A stdlib value builtin that the standard library DECLARES as implementing a
// built-in interface must keep its admission — `Range<int>` at
// `IEnumerable<int>` (stdlib §9.8), `TimeSpan` at `IFormattable` (stdlib
// §2.18: "The primitive and temporal types are intrinsically formattable").
// Those twins are GREEN on the base and on the tip, so they are not gtest rows
// (lane contract §7): they are harvested into the conformance corpus from this
// lane's probe directory (`corpus-candidates/`).

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// True iff some ERROR-severity diagnostic contains `needle`.
bool hasErrorContaining(const JitResult& r, const std::string& needle) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find(needle) != std::string::npos)
            return true;
    return false;
}

}  // namespace

// ============================================================================
// #10466's REPRO — the issue's own program, verbatim: a stdlib value builtin
// at `where T: IDisposable`.
//
// RED on the base (the program compiled with NO diagnostic) and GREEN with the
// fix (the §14.2 diagnostic fires at the instantiation site).
// ============================================================================

// per §9.7 / §14.2 (stdlib §2.5), fix #10466
BEZEL_TEST(decl_less_builtin_iface_bound_value_builtin_10466,
           time_span_at_idisposable_bound_is_rejected_9_7) {
    auto r = runAot(R"(
module M;
public class Repo<T> where T: IDisposable
end Repo;
public class Use
  private _r: Repo<TimeSpan>?;
end Use;
public class Program
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "does not satisfy the constraint `where T: IDisposable`"));
    BEZEL_EXPECT_FALSE(r.ran);
}
