// Regression for #10659: §14.2 rule 1's "declares the matching members" half
// was not read AT ALL for a declaration-less built-in interface bound, so
// `class C: IFormattable` with no `ToString(format)` was admitted
// (§14.2, stdlib §2.18, v0.361).
//
// THE RULE
// ========
// spec §14.2 (v0.361) *Interface conformance* (docs/Bezel_Language_Spec.md):
//
//   "1. **T is a class** that lists I (or any interface extending I) in its
//    inheritance clause, that inherits from a class which conforms to I, or
//    that conforms **implicitly** — every class conforms to `IDisposable`
//    without listing it (§28.2). **Implementation may be direct (the class
//    declares the matching members), inherited (a base class declares them),
//    or compiler-generated (the implicit `Dispose`).**"
//
// and *Type-parameter bounds*:
//
//   "`where T: IFoo` admits exactly the substitutions for which T conforms to
//    `IFoo` per the rule above."
//
// stdlib §2.18 (v0.361) declares the member the rule means:
//
//   public interface IFormattable
//     method ToString(format: string): string;
//   end IFormattable;
//
// THE DEFECT
// ==========
// The DECLARATION-LESS built-in interfaces carry NO synthesized declaration, so
// the §14.2 walk has no interface list to read and both sites DEFER. The
// compiler's own tables then answered the question by the candidate's
// INHERITANCE CLAUSE alone — `sema::declaresBuiltinInterface`
// (src/sema/SymbolCollection.cpp) matches the head name in
// `TypeSymbol::nonSymbolBaseRefs` and never looks at the candidate's MEMBERS.
//
// MEASURED on the base (the staging tip a7bb652ca, which carries the #10687
// fix d13138b4a and its fix-forward a7bb652ca, the #10696 fix 5798c8817 and
// the #10693 fix 7bc636c9aa), with the issue's own repro:
//
//   `Repo<C>` where `class C: IFormattable` (NO `ToString(format)`), at
//       `where T: IFormattable`     ACCEPTED (no diagnostic) — WRONG
//
// (`build/bezelc` on the base: exit 0, no output at all.) The consequence: a
// generic BODY bounded `where T: IFormattable` may then call `x.ToString("F2")`
// on a candidate that has no such member.
//
// THE FIX
// =======
// The shared §14.2 predicate `candidateConformsToDeclLessBuiltinIface`
// (sema/TypeBoundConformance.hpp; defined in src/sema/TypeResolution_Checks.cpp)
// reads the CLASS's members as well as its inheritance clause, at the BOUND's
// own head — the same reading the value kinds' half already had (#10533). The
// search covers the class AND its base-class closure, because §14.2 rule 1
// admits the INHERITED implementation ("inherited (a base class declares
// them)").
//
// THE ROWS
// ========
// Two REJECT rows, each RED on the base (the program compiled with NO
// diagnostic) and GREEN with the fix (the §14.2 diagnostic fires at the
// instantiation site):
//   * the issue's own repro — a CLASS at `IFormattable` (rule 1);
//   * the same omission reached THROUGH A USER INTERFACE — `interface
//     IMyFmt: IFormattable` and `class C: IMyFmt` — so the obligation is
//     read on the walk that reaches the built-in head through a user
//     interface, not only on a direct listing.
//
// The suite's one BOUNDARY CONTROL is the MIRROR a naive fix breaks: a class
// that INHERITS the member from a base class must still be ADMITTED (§14.2
// rule 1's "inherited (a base class declares them)"), and a fix that required
// the candidate ITSELF to declare the member would refuse it. That control is
// GREEN on both arms by design and RED under that wrong fix (named in the
// commit body); it runs 200 rounds and asserts the printed value, so the
// leak oracle has something to observe.
//
// The ADMITTING TWIN — a class that DECLARES `ToString(format: string):
// string` — is GREEN on the base, so it is NOT a gtest row (lane contract
// §7): it is harvested into the conformance corpus from this lane's probe
// directory (`corpus-candidates/`).

#include <iostream>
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

// The concatenated text of every diagnostic — the ASan / LSan report reaches
// the harness inside a diagnostic message.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The §14.2 refusal: the driver REJECTED the program at compile time, at a
// real source location (so the row is not green because the compiler CRASHED
// — `failedAtCompileTimeWithRealLocation` answers both), the diagnostic names
// the constraint, the program never runs, and it prints nothing at all.
void expectRefused(const JitResult& r, const std::string& constraint) {
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "does not satisfy the constraint `" + constraint + "`"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "");
    assertNoLeak(r);
}

}  // namespace

// ============================================================================
// #10659's REPRO — the issue's own program, verbatim: a class that lists
// `IFormattable` and declares NO member, at `where T: IFormattable`.
//
// RED on the base (the program compiled with NO diagnostic) and GREEN with the
// fix (the §14.2 diagnostic fires at the instantiation site).
// ============================================================================

// per §14.2 rule 1 and stdlib §2.18 (v0.361), fix #10659
BEZEL_TEST(builtin_iface_class_member_10659,
           class_listing_iformattable_without_member_is_refused_at_iformattable_bound_14_2) {
    auto r = runAot(R"(
module M;
public class C: IFormattable
end C;
public class Repo<T> where T: IFormattable
end Repo;
public class Use
  private _r: Repo<C>?;
end Use;
public class Program
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
)");
    expectRefused(r, "where T: IFormattable");
}

// ============================================================================
// The same omission reached THROUGH A USER INTERFACE: `interface IMyFmt:
// IFormattable` and `class C: IMyFmt` — §14.2 rule 1 reads "lists I (or any
// interface extending I) in its inheritance clause", so the class conforms to
// `IFormattable` and owes its member.
//
// RED on the base (the program compiled with NO diagnostic) and GREEN with the
// fix.
// ============================================================================

// per §14.2 rule 1 and stdlib §2.18 (v0.361), fix #10659
BEZEL_TEST(builtin_iface_class_member_10659,
           class_listing_a_user_interface_over_iformattable_without_member_is_refused_at_iformattable_bound_14_2) {
    auto r = runAot(R"(
module M;
public interface IMyFmt: IFormattable
end IMyFmt;
public class C: IMyFmt
end C;
public class Repo<T> where T: IFormattable
end Repo;
public class Use
  private _r: Repo<C>?;
end Use;
public class Program
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
)");
    expectRefused(r, "where T: IFormattable");
}

// ============================================================================
// The suite's BOUNDARY CONTROL — the MIRROR a naive fix breaks.
//
// §14.2 rule 1: "Implementation may be direct (the class declares the
// matching members), INHERITED (a base class declares them), or
// compiler-generated (the implicit `Dispose`)." A class that INHERITS
// `ToString(format: string): string` from a base class CONFORMS, so it must
// still be admitted at `where T: IFormattable` — a fix that required the
// candidate ITSELF to declare the member would refuse it.
//
// GREEN on both arms by design; RED under that wrong fix (named in the commit
// body). The program runs 200 rounds and prints on each turn, so the "the
// program did not run" assertion is an observation and not a tautology, and
// the leak oracle has something to observe.
// ============================================================================

// per §14.2 rule 1 and stdlib §2.18 (v0.361), fix #10659
BEZEL_TEST(builtin_iface_class_member_10659,
           class_inheriting_iformattable_member_from_a_base_is_admitted_14_2) {
    auto r = runAot(R"(
module M;
public class Base
  public method ToString(format: string): string => "x";
end Base;
public class C: Base, IFormattable
end C;
public class Repo<T> where T: IFormattable
end Repo;
public class Use
  private _r: Repo<C>?;
end Use;
public class Program
  public static method Main()
    var i: int := 0;
    while i < 200 do
      using var u: Use := new Use();
      Console.WriteLine("ok");
      i := i + 1;
    end while;
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    std::string expected;
    for (int i = 0; i < 200; ++i) expected += "ok\n";
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
    assertNoLeak(r);
}
