// Regression for #10467: a RECORD is admitted at a DECLARATION-LESS built-in
// interface bound (`IEnumerable<int>`, `IFormattable`), where a `string` at the
// same bound is REFUSED (§14.2, v0.361).
//
// THE RULE
// ========
// spec §14.2 (v0.361) *Interface conformance* (docs/Bezel_Language_Spec.md):
//
//   "2. **T is a record** that lists I (or any interface extending I) in its
//    inheritance clause and declares matching members"
//
// and *Type-parameter bounds*:
//
//   "`where T: IFoo` admits exactly the substitutions for which T conforms to
//    `IFoo` per the rule above."
//
// A record that lists NO interface therefore conforms to NO interface, and a
// `where T: IEnumerable<int>` bound must not admit it.
//
// THE DEFECT
// ==========
// `IEnumerable<T>` and `IFormattable` are NULL-DECLARATION builtins: the
// compiler mints no `TypeSymbol` for them, so the §14.2 walk has no interface
// list to read and BOTH sites DEFERRED the bound. The compiler's own table
// then decided the PRIMITIVE candidate (`primitiveRejectedByDeclLessIterationIface`,
// src/sema/TypeRef.hpp — `string` at `IEnumerable<int>` is refused, because a
// string is a sequence of `char`), but there was NO table for a RECORD
// candidate, so a record that declares no such interface was ADMITTED
// SILENTLY.
//
// MEASURED on the base r30-c1 (588101359), with the issue's own repro:
//
//   `Repo<PlainRec>` at `where T: IEnumerable<int>`  ACCEPTED (no diagnostic)
//   `Repo<PlainRec>` at `where T: IFormattable`      ACCEPTED (no diagnostic)
//   `Repo<string>`     at `where T: IEnumerable<int>`  REFUSED
//   `Repo<PlainRec>`  at `where T: IDisposable`       REFUSED
//
// so the answer depended on the BOUND, not on the candidate — the opposite of
// §14.2's rule, which asks the candidate.
//
// THE FIX
// =======
// `candidateConformsToDeclLessBuiltinIface` (sema/TypeBoundConformance.hpp) —
// the SHARED §14.2 predicate the type NAMING site
// (`Resolver::checkOneConstraint`, src/sema/TypeResolution_Checks.cpp) and the
// type-argument CALL site (`ExprTC::checkMethodGenericConstraints`,
// src/sema/ExprTypecheck_Calls.cpp) read, so the two cannot drift.
//
// THE ADMITTING TWINS
// ===================
// A record that DOES list the interface (or an interface extending it) must
// keep its admission — §14.2 rule 2 — and so must every built-in the
// standard library DECLARES as implementing the interface (`string` at
// `IEnumerable<char>`, stdlib §9.6; `Array<int>` at `IEnumerable<int>`,
// stdlib §4.4; `Range<int>` at `IEnumerable<int>`, stdlib §9.8; the temporal
// types at `IFormattable`, stdlib §2.18). Those twins are GREEN on the base
// and on the tip, so they are not gtest rows (lane contract §7): they are
// harvested into the conformance corpus from this lane's probe directory
// (`corpus-candidates/`).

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
// #10467's REPRO A — the issue's own program, verbatim: a plain record at
// `where T: IEnumerable<int>`.
//
// RED on the base (the program compiled with NO diagnostic) and GREEN with the
// fix (the §14.2 diagnostic fires at the instantiation site).
// ============================================================================

// per §14.2 rule 2 (v0.361), fix #10467
BEZEL_TEST(decl_less_builtin_iface_bound_record_10467,
           record_at_ienumerable_bound_is_rejected_14_2) {
    auto r = runAot(R"(
module M;
public record PlainRec
  public method N(): int
    return 1;
  end N;
end PlainRec;
public class Repo<T> where T: IEnumerable<int>
end Repo;
public class Use
  private _r: Repo<PlainRec>?;
end Use;
public class Program
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "does not satisfy the constraint `where T: IEnumerable<int>`"));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ============================================================================
// #10467's REPRO B — the same program with `where T: IFormattable`.
//
// `IFormattable` is the OTHER null-declaration builtin the issue names
// (stdlib §2.18), and it is a different head: a record that lists
// `IFormattable` must keep its admission, so the arm must be head-aware and
// not a blanket refusal of every record.
// ============================================================================

// per §14.2 rule 2 (v0.361), fix #10467
BEZEL_TEST(decl_less_builtin_iface_bound_record_10467,
           record_at_iformattable_bound_is_rejected_14_2) {
    auto r = runAot(R"(
module M;
public record PlainRec
  public method N(): int
    return 1;
  end N;
end PlainRec;
public class Repo<T> where T: IFormattable
end Repo;
public class Use
  private _r: Repo<PlainRec>?;
end Use;
public class Program
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "does not satisfy the constraint `where T: IFormattable`"));
    BEZEL_EXPECT_FALSE(r.ran);
}
