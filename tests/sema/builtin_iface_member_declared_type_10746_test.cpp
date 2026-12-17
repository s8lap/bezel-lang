// Issue #10746 — a DECLARATION-LESS built-in interface's §14.2 obligation is
// discharged by a member matching NAME and ARITY only: a class that lists
// `IFormattable` and declares `ToString(format: int): string` conforms, though
// stdlib §2.18 declares `ToString(format: string): string` (§11.2, v0.361).
//
// --- THE NORMATIVE SENTENCES (CHECKED in docs/, v0.361) ----------------------
//
// spec §11.2 (v0.361) *Interface declaration*: "A member **matches** an
// interface member when it is declared `public`, has the same name, the same
// arity (parameter count), the same number of type parameters of its own,
// the same parameter modifiers (`ref`, `out`, `owned`, `scoped`), parameter
// types that are exactly equal under the interface's substitution, and a
// return type that are exactly equal under the interface's substitution — and,
// for a generic method, a constraint set equivalent to the interface method's
// (§14.2)."
//
// spec §14.2 (v0.361) *Interface conformance* rule 1: "**T is a class** that
// lists I (or any interface extending I) in its inheritance clause … and
// DECLARES MATCHING MEMBERS" — and "A mismatch in any position is a compile
// error at the implementing class".
//
// stdlib §2.18 (v0.361) `IFormattable`:
//
//   public interface IFormattable
//     method ToString(format: string): string;
//   end IFormattable;
//
// --- THE DEFECT (MEASURED on this lane's base, r30-c1) ---------------------
//
// The built-in interfaces carry NO synthesized declaration, so the compiler's
// own table `kBuiltinIfaceMembers` (src/sema/TypeResolution_Checks.cpp) is
// the member list, and its predicate `candidateDeclaresMember` matched by
// NAME and ARITY — and, since fix #10717, by PUBLICNESS too. §11.2's own
// rule asks for more: the parameter types and the return type must be
// "exactly equal under the interface's substitution". So a class whose
// `ToString` has a DIFFERENT parameter type or a DIFFERENT return type
// discharged the obligation, and the compiler admitted a conforming type
// whose member has a different shape:
//
//   public class C: IFormattable
//     public method ToString(format: int): string => "x";   // WRONG shape
//   end C;
//   public class Repo<T> where T: IFormattable end Repo;
//   public class Use
//     private _r: Repo<C>?;
//   end Use;
//
// -> COMPILED, no diagnostic.
//
// The USER-declared-interface spelling of the same mistake is refused (the
// base refuses it): "method `M` does not match interface `IFoo`'s member `M`
// on parameter 1 — parameter types must match exactly under the interface's
// substitution, with only the T -> T? nullability widening admitted (§11.2)".
// So two spellings of one rule disagreed.
//
// --- THE FIX ----------------------------------------------------------------
//
// `candidateDeclaresMember` now compares the DECLARED TYPES as well: the
// parameter types and the return type (strictly — §11.2 is strict on returns:
// no covariance, no widening), under the interface's substitution.
//
// The parameter comparison is the HOUSE'S OWN: the user-interface path's
// §11.2 comparison, extracted into one named component
// (`IfaceMemberTypeCompare`) that BOTH paths read.  So §11.2's clause-1
// `T -> T?` widening is admitted on a by-value parameter for EVERY declared
// type — the interface's own type parameter AND a CONCRETE one (`T` is a
// metavariable for a type) — exactly as the user-interface path has always
// admitted it.
//
// (The FIRST attempt at this comparison wrote its own, narrower rule and so
// refused the widening at a CONCRETE built-in parameter — finding F1 of the
// review rev-m23.  This is the fix-forward: ONE comparison, TWO paths.)
//
// --- THE ROWS ---------------------------------------------------------------
//
// The two REJECT rows are RED on the base: the base ACCEPTS every one of
// them (no diagnostic at all).  The BOUNDARY CONTROL is green on both arms —
// it asserts the behaviour that must NOT change, and it is named in the
// commit body with the wrong fix it would catch.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// A candidate that lists `IFormattable` and declares `ToString` with the
// shape `member` spells, used as the type argument of a `Repo<T>` bounded
// `where T: IFormattable` — the site where §14.2's conformance question is
// asked.
std::string prog(const std::string& member) {
    return "module M; "
           "public class C: IFormattable "
           "  public method " + member + "; "
           "end C; "
           "public class Repo<T> where T: IFormattable end Repo; "
           "public class Use "
           "  private _r: Repo<C>?; "
           "end Use; "
           "public class Program "
           "  public static method Main(): int "
           "    return 0; "
           "  end Main; "
           "end Program;";
}

// A genuine compile-time rejection carrying `needle` in its message.  The
// oracle asks for the REFUSAL at a real source location, so a row is not
// green because the compiler crashed.
bool rejectsWith(const std::string& src, const char* needle) {
    auto r = runAot(src);
    if (r.ran) return false;
    if (!failedAtCompileTimeWithRealLocation(r)) return false;
    return diagnosticMessageContains(r, needle);
}

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the checked AOT harness embeds in the diagnostic message when ASan / LSan
// fires (the pattern the neighbouring leak rows use).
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

}  // namespace

// --- THE REJECT ROWS: a member whose DECLARED TYPE differs ------------------

// The issue's own repro shape: the PARAMETER type differs from stdlib §2.18's
// `ToString(format: string): string` — the parameter is an `int` where the
// interface declares a `string`. §11.2: the parameter types must be "exactly
// equal under the interface's substitution".
BEZEL_TEST(builtin_iface_member_declared_type_10746,
           issue_repro_param_type_mismatch_is_refused) {
    BEZEL_EXPECT_TRUE(rejectsWith(
        prog("ToString(format: int): string => \"x\""),
        "does not satisfy the constraint `where T: IFormattable`"));
}

// The RETURN type differs: the member returns an `int` where stdlib §2.18
// declares a `string`. §11.2: the return type must be "exactly equal under
// the interface's substitution" — strictly: no covariance, no widening.
BEZEL_TEST(builtin_iface_member_declared_type_10746,
           issue_repro_return_type_mismatch_is_refused) {
    BEZEL_EXPECT_TRUE(rejectsWith(
        prog("ToString(format: string): int => 1"),
        "does not satisfy the constraint `where T: IFormattable`"));
}

// --- THE ADMIT ROW: §11.2's parameter-nullability widening -------------------

// §11.2 clause 1: "An implementation may declare a parameter as `T?` where
// the interface requires `T` (the implementation accepts more inputs than the
// interface promises to pass)."  `T` is a METAVARIABLE for a type — §11.2
// does NOT restrict the widening to the interface's own type parameter — so
// the widening is admitted at a CONCRETE built-in interface parameter too:
// stdlib §2.18 declares `IFormattable.ToString(format: string): string` and
// the implementation declares `ToString(format: string?): string`.
//
// The house's OWN user-interface path admits the identical shape — the pinned
// row `tests/sema/interface_conformance_subst_signature_2186_test.cpp`
// (ACCEPT control 4) pins the same widening at a USER interface, and the
// house's own synthesized `IComparable<int>` admits it too — so a built-in
// path that refuses it over-rejects a legal program.
//
// The row asserts BOTH directions of the ONE rule: the WIDENED member is
// admitted, and the member whose parameter type is a DIFFERENT type (the
// issue's own repro) is still REFUSED — the widening is the ONE admitted
// difference, not a blanket licence.
BEZEL_TEST(builtin_iface_member_declared_type_10746,
           iformattable_nullable_param_widening_is_admitted) {
    auto r = runAot(R"(
module M;
public class C: IFormattable
  public method ToString(format: string?): string => "x";
end C;
public class Repo<T> where T: IFormattable end Repo;
public class Use
  private _r: Repo<C>?;
end Use;
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    assertNoLeak(r);
    // The issue's own repro — the parameter type is a DIFFERENT type, not a
    // WIDENING of the interface's — is still refused.
    BEZEL_EXPECT_TRUE(rejectsWith(
        prog("ToString(format: int): string => \"x\""),
        "does not satisfy the constraint `where T: IFormattable`"));
}

// --- THE BOUNDARY CONTROL (green on both arms; named in the commit body) --

// CONTROL — the CONFORMING member must still be admitted: a class that lists
// `IFormattable` and declares `ToString(format: string): string` — stdlib
// §2.18's own shape — conforms, and the program compiles and runs.  A fix
// that compared the types too strictly (or refused every `IFormattable`
// candidate) would refuse this program; the row asserts the printed value
// and the exit code over 200 rounds, so the leak oracle has something to
// observe.
BEZEL_TEST(builtin_iface_member_declared_type_10746,
           iformattable_conforming_member_is_admitted) {
    auto r = runAot(R"(
module M;
public class C: IFormattable
  public method ToString(format: string): string => format;
end C;
public class Repo<T> where T: IFormattable end Repo;
public class Use
  private _r: Repo<C>?;
end Use;
public class Program
  public static method Main(): int
    var c := new C();
    var i := 0;
    while i < 200 do
      Console.WriteLine(c.ToString("F2"));
      i := i + 1;
    end while;
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    std::string expected;
    for (int i = 0; i < 200; ++i) expected += "F2\n";
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
    assertNoLeak(r);
}
