// #9382 (§14.2 *Interface conformance* rule 1, stdlib §1 / §2.17, v0.377):
// a BUILT-IN CLASS is not checked against a SYNTHESIZED BUILT-IN interface
// bound, so it is admitted silently.
//
// THE DEFECT. §14.2 *Interface conformance* enumerates the ways a type
// conforms to an interface:
//
//   1. "T is a class that lists I (or any interface extending I) in its
//      inheritance clause, that inherits from a class which conforms to I, or
//      that conforms implicitly — every class conforms to `IDisposable`
//      without listing it";
//   2. a record that lists I and declares matching members;
//   3. T is I itself, or an interface extending I;
//   4. an enum that lists I and declares matching members;
//   5. a primitive, through its standard-library declaration and the
//      compiler-provided conformances of §11.8;
//   6. a type parameter whose constraints guarantee conformance;
//   7. a choice that lists I and declares matching members.
//
// A BUILT-IN CLASS — `FormatException`, `Exception`, `StringBuilder`,
// `Random`, `CancellationTokenSource`, … — has no user declaration, lists no
// interface, inherits from no conforming class, and is not a primitive, a
// record, an enum, a choice or a type parameter. So it conforms to a bound
// ONLY where the standard library's own declarations say so: stdlib §1 /
// §2.17 mark a CLOSED set of classes `: Exception, IFailure` — `IOException`
// (and the classes deriving from it, stdlib §7.5);
// `TimeoutException` (stdlib §6.1), `ChannelClosedException` and
// `ChannelFullException` (stdlib §6.9) — and mark no other built-in class.
//
// The compiler's own tables answer this question for every OTHER family: a
// built-in GENERIC at a synthesized bound (#10156's arm), a STDLIB VALUE
// BUILTIN (#8755's arm), a PRIMITIVE (§14.2 rule 5 — #10486's arm), and a
// USER interface bound (#10125's arm). A built-in CLASS had no arm, so it
// fell through the call site's deferral
// (`if (argRef->kind != TypeRef::Kind::Primitive) continue;`) and the
// naming site's equivalent deferral, and was ADMITTED.
//
// The consequence is an answer that depends on the BOUND rather than on the
// candidate: the same `FormatException` was REFUSED at a user interface
// bound (`where T: IRetry`) and ADMITTED at `where T: IFailure`.
//
// ORACLE. `runAot` — the strict AOT path. Every row asserts that the
// program was REFUSED at a real source location and that the diagnostic is
// the §14.2 constraint refusal.
//
// The base-green ADMITTING TWINS — the marked `IOException` family at the
// same bound, a user class that lists the interface, the primitives and the
// stdlib value builtins — are in the lane's `corpus-candidates/` directory,
// because a program that is green on both arms is not a gtest row (lane
// contract §7).

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// The oracle for a REFUSED program: it did not run, it was refused at a real
// source location (never a crash, a timeout or a sanitizer report), and the
// diagnostic is the §14.2 constraint refusal naming the bound.
void expectRefusedAtBound(const bezel::test::JitResult& r,
                           const char* argument, const char* bound) {
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "does not satisfy the constraint"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, argument));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, bound));
}

// The CALL site: a generic method's own `where` clause, checked at the call
// (§14.5 *Constraints* / §14.2 *Type-parameter bounds*).
std::string callSiteProgram(const std::string& bound,
                             const std::string& argument) {
    return "module M9382;\n"
           "public class Check\n"
           "  public static method F<T>(): int where T: " + bound +
           " => 1;\n"
           "end Check;\n"
           "public class P\n"
           "  public static method Main(): int\n"
           "    var v := Check.F<" + argument + ">();\n"
           "    return 0;\n"
           "  end Main;\n"
           "end P;\n";
}

// The NAMING site: a generic TYPE's own `where` clause, checked at the
// instantiation site (§14.1 *Instantiation and its site*).
std::string namingSiteProgram(const std::string& bound,
                              const std::string& argument) {
    return "module M9382N;\n"
           "public class Box<T> where T: " + bound + "\n"
           "end Box;\n"
           "public class P\n"
           "  public static method Main(): int\n"
           "    var b := new Box<" + argument + ">();\n"
           "    return 0;\n"
           "  end Main;\n"
           "end P;\n";
}

}  // namespace

// ===========================================================================
// §14.2 rule 1 — the CALL site, at the `IFailure` marker.
// ===========================================================================

// `Check.Fails<FormatException>()` at `where T: IFailure`.
//
// §31.4's marker is declared by the standard library for a CLOSED set of
// classes (stdlib §1 / §2.17); `FormatException` is not among them — it is
// one of the program-caused classes the standard library leaves unmarked.
//
// On the base this program COMPILED CLEAN (rc=0) — the built-in class fell
// through the call site's deferral and was admitted.
BEZEL_TEST(sema_builtin_class_synth_iface_bound_9382,
           builtin_class_at_the_failure_marker_bound_is_rejected_at_the_call) {
    auto r = runAot(callSiteProgram("IFailure", "FormatException"));
    expectRefusedAtBound(r, "FormatException", "IFailure");
}

// ===========================================================================
// §14.2 rule 1 — the NAMING site, at the same bound.
// ===========================================================================

// The OTHER of the two §14.2 sites: the type-argument site inside a generic
// type's instantiation. §14.1 *Instantiation and its site*: "Wherever a rule
// of this specification fires at the instantiation site — … this section's
// constraint checks (§14.2) — it fires at every such site", so the refusal
// must read the same at both.
//
// On the base this program COMPILED CLEAN (rc=0) as well.
BEZEL_TEST(sema_builtin_class_synth_iface_bound_9382,
           builtin_class_at_the_failure_marker_bound_is_rejected_at_the_naming) {
    auto r = runAot(namingSiteProgram("IFailure", "FormatException"));
    expectRefusedAtBound(r, "FormatException", "IFailure");
}

// ===========================================================================
// §14.2 rule 1 — the OTHER synthesized heads, and a non-exception class.
// ===========================================================================

// `Check.F<StringBuilder>()` at `where T: IComparable<int>`.
//
// `IComparable<T>` is one of the synthesized built-in interfaces the
// compiler mints a declaration for (§11.8 / stdlib §2.8); the standard
// library declares that conformance for the PRIMITIVES (stdlib §9) and the
// stdlib VALUE builtins (stdlib §2.5 / §2.6 / §2.19) alone — for no built-in
// CLASS. `StringBuilder` is a built-in class, so it conforms to nothing
// here.
//
// On the base this program COMPILED CLEAN (rc=0): the built-in class fell
// through the call site's deferral for EVERY synthesized head, not only for
// the `IFailure` marker.
BEZEL_TEST(sema_builtin_class_synth_iface_bound_9382,
           builtin_class_at_a_comparison_interface_bound_is_rejected) {
    auto r = runAot(callSiteProgram("IComparable<int>", "StringBuilder"));
    expectRefusedAtBound(r, "StringBuilder", "IComparable<int>");
}
