// Regression tests for issue #10475 — a CLASS PRIMARY-CONSTRUCTOR
// parameter's `:= Expr` default is not checked for type compatibility, so a
// default of an unrelated type is admitted and stores the wrong bits.
//
// THE ISSUE'S REPRO (v0.361, §5.1 / §22.5 / §22.10):
//
//     public class Box(x: int, y: string := 5)
//       public method GetY(): string
//         return y;
//       end GetY;
//     end Box;
//     // new Box(1) -> SEGV
//
// MEASURED on r30-c1 (dd0381abb): the compiler ACCEPTED the declaration
// (rc=0, no diagnostic). At runtime `new Box(1)` SEGFAULTED (rc 139) — the
// `int` default was stored into the `string` slot. Two sibling shapes were
// admitted the same way: `class Box(x: int, y: int := "abc")` printed a
// POINTER (2470208) — a `string` stored in an `int` slot — and
// `class Box(x: int, y: byte := 300)` printed 44, because §5.1's constant
// narrowing never ran (300 does not fit a `byte`).
//
// THE SITE. §22.10 puts a primary-constructor parameter's `:= Expr` default
// in the class HEADER, and §22.5 *Permitted default-value expressions*
// requires the default-value expression to be "type-compatible with the
// parameter's declared type". §5.1 is the rule that decides that
// compatibility: its conversion table is CLOSED, its "never implicit" bullets
// exclude `string` → `int` and `int` → `string`, and its constant-narrowing
// clause admits a compile-time constant "to any integer type whose range
// contains its value" and makes a constant that does not fit "a compile
// error at the conversion site — never a silent truncation". §5.1's constant
// narrowing "applies at every position where this section's implicit
// conversions apply — there is no position carve-out: … and default
// arguments", so the §22.10 position is one of them.
//
// The METHOD / declared-constructor parameter default site has run that
// check since #8687 (v0.361) and rejects all three shapes with "the default
// value of parameter `y` has a type that is not implicitly convertible to the
// target type (§5.1)". The PRIMARY-CONSTRUCTOR site ran no assignability
// check at all — only the #3750 owned-producer check.
//
// THE FIX. The class primary-constructor parameter default site
// (`ExprTC::visitPrimaryCtorDefaults`) now runs the SAME §5.1 screen the
// method site runs: the `!mentionsUnsubstitutedTypeParam` arm. The §14.1
// deferral (#2926) still guards every target that names an UNSUBSTITUTED
// type parameter, so a default whose target is a bare type parameter keeps
// its own gates (#10470's primitive gate, #10453's class/record gate).
//
// ORACLE. `runAot`. Each reject row asserts the rejection AND the
// diagnostic's own wording — the site's phrase ("the default value of
// parameter `y`") AND the general §5.1 lead ("is not implicitly convertible
// to the target type (§5.1)") — so a row cannot pass on an unrelated
// rejection, and it asserts the reject was a COMPILE-time reject with a real
// location (never a crash, a timeout or a sanitizer report).
//
// The runtime leg the issue measured (a SEGV, a pointer printed for an `int`,
// a truncated constant) has nothing left to observe: with the fix the
// program no longer compiles, so there is no run, no stdout and no exit code
// to assert. The two ACCEPT rows below carry the runtime oracle instead.
//
// The two ACCEPT rows are the suite's NAMED BOUNDARY CONTROLS: they are
// green on the base and on the fix, and each is RED under the wrong fix the
// commit body names. Every other admitting twin of this shape is a corpus
// candidate under the lane's probe directory (`corpus-candidates/`).
//
// Cite: spec §5.1 (implicit conversions — the closed table; constant
// narrowing; default-argument typing), §22.5 (*Permitted default-value
// expressions*), §22.10 (*Primary constructors*), v0.361. Related: #8687
// (the method / declared-constructor twin — the wording), #10470 (the
// type-parameter gate at the same site), #3750 (the owned-producer check at
// the same site), #2926 (the §14.1 deferral this arm keeps for unsubstituted
// type parameters).

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::checkedToolchainSkipped;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// The §22.5 site's own `what` — the default value of a PARAMETER. The SAME
// phrase the #8687 method site reports (one rule, one needle). A row that
// pinned only the general lead would also pass on the local-variable
// diagnostic, so the site's own phrase is pinned too.
constexpr const char* kDefaultValueOfParameter = "default value of parameter";

// The general `checkAssignable` arm's lead — the wording every §5.1
// conversion site reports.
constexpr const char* kNotImplicitlyConvertible =
    "is not implicitly convertible to the target type (§5.1)";

// §5.1's constant-narrowing range error, in the spec's own words.
constexpr const char* kConstantRange =
    "a constant whose value does not fit the target's range";

// True when the program was REJECTED at compile time with a real location,
// and one Error diagnostic carries BOTH the site's own phrase and the
// general §5.1 lead.
bool rejectedAtDefaultValueSite(const std::string& program,
                                const char* extraNeedle = nullptr) {
    auto r = runAot(program);
    if (r.ran) return false;
    if (!failedAtCompileTimeWithRealLocation(r)) return false;
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Error) continue;
        if (d.message.find(kDefaultValueOfParameter) == std::string::npos)
            continue;
        if (d.message.find(kNotImplicitlyConvertible) == std::string::npos)
            continue;
        if (extraNeedle &&
            d.message.find(extraNeedle) == std::string::npos)
            continue;
        return true;
    }
    return false;
}

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the EXACT expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// ═════════ Reject rows ════════════════════════════════════════════════════

// THE ISSUE'S OWN REPRO. `class Box(x: int, y: string := 5)` — an `int`
// default at a `string` parameter.
//
// MEASURED on the pre-fix compiler (r30-c1, dd0381abb): the program
// compiled clean and `new Box(1)` SEGFAULTED at runtime (rc 139). This row
// FAILS there (the program is accepted), and the compile diagnostic is the
// same one the METHOD site already gives for the same shape.
BEZEL_TEST(primary_ctor_default_type_check_10475,
           issue_repro_int_default_into_string_parameter_rejected_spec_5_1) {
    BEZEL_EXPECT_TRUE(rejectedAtDefaultValueSite(R"BZ(
module Repro;
public class Box(x: int, y: string := 5)
  public method GetY(): string
    return y;
  end GetY;
end Box;
public class Program
  public static method Main(): int
    var b := new Box(1);
    Console.WriteLine(b.GetY());
    return 0;
  end Main;
end Program;
)BZ"));
}

// The TYPE-CONFUSION twin: a `string` default at an `int` parameter. §5.1's
// table has no `string` → `int` row (and no `int` → `string` row), and the
// "never implicit" bullets exclude the signedness and enum cases.
//
// MEASURED on the pre-fix compiler: the program compiled clean and printed a
// POINTER (2470208) — a `string` stored in an `int` slot.
BEZEL_TEST(primary_ctor_default_type_check_10475,
           string_default_into_int_parameter_rejected_spec_5_1) {
    BEZEL_EXPECT_TRUE(rejectedAtDefaultValueSite(R"BZ(
module Repro;
public class Box(x: int, y: int := "abc")
  public method GetY(): int
    return y;
  end GetY;
end Box;
public class Program
  public static method Main(): int
    var b := new Box(1);
    Console.WriteLine(b.GetY());
    return 0;
  end Main;
end Program;
)BZ"));
}

// §5.1's CONSTANT NARROWING at the §22.10 position: 300 does not fit a
// `byte`, and a constant whose value does not fit the target's range is "a
// compile error at the conversion site — never a silent truncation".
//
// MEASURED on the pre-fix compiler: the program compiled clean and printed
// 44 (the low byte of 300) — the narrowing never ran.
BEZEL_TEST(primary_ctor_default_type_check_10475,
           out_of_range_constant_default_rejected_spec_5_1) {
    BEZEL_EXPECT_TRUE(rejectedAtDefaultValueSite(R"BZ(
module Repro;
public class Box(x: int, y: byte := 300)
  public method GetY(): byte
    return y;
  end GetY;
end Box;
public class Program
  public static method Main(): int
    var b := new Box(1);
    Console.WriteLine(b.GetY());
    return 0;
  end Main;
end Program;
)BZ", kConstantRange));
}

// A NESTED class's primary-constructor parameter default is the SAME §22.10
// position and the same §22.5 rule as a top-level class's — the site is
// reached through `visitMember`'s `NestedTypeMember` arm.
//
// MEASURED on the pre-fix compiler: the program compiled clean and
// `new Outer.Inner(1)` SEGFAULTED at runtime (rc 139).
BEZEL_TEST(primary_ctor_default_type_check_10475,
           nested_class_primary_ctor_default_rejected_spec_5_1) {
    BEZEL_EXPECT_TRUE(rejectedAtDefaultValueSite(R"BZ(
module Repro;
public class Outer
  public class Inner(x: int, y: string := 5)
    public method GetY(): string
      return y;
    end GetY;
  end Inner;
end Outer;
public class Program
  public static method Main(): int
    var i := new Outer.Inner(1);
    Console.WriteLine(i.GetY());
    return 0;
  end Main;
end Program;
)BZ"));
}

// ═════════ Named boundary controls (green on BOTH arms) ═══════════════════
// These two rows are the suite's named controls: each is green on the base
// and on the fix, and each is RED under the wrong fix the commit body names.
// The other admitting twins of this shape are corpus candidates under the
// lane's probe directory (`corpus-candidates/`), as the lane brief asks.

// CONTROL 1 — the legal spelling: `y: string := "abc"`. §5.1's identity
// conversion admits it (§22.5), the default's value reaches the parameter,
// and the program reads it back. The program runs the construction 200 times
// so the sanitizer leg has a leak signal.
//
// WRONG FIX CAUGHT: a fix that rejects the primary-constructor default site
// wholesale — or one that rejects a reference-typed default — would reject
// this row. MEASURED on the base and on the fix: this program is admitted
// (rc=0), prints `abc` and leaks nothing.
BEZEL_TEST(primary_ctor_default_type_check_10475,
           legal_string_default_admitted_spec_22_5) {
    auto r = runAot(R"BZ(
module Repro;
public class Box(x: int, y: string := "abc")
  public method GetY(): string
    return y;
  end GetY;
end Box;
public class Program
  public static method Main(): int
    var last: string := "";
    for var i in 0..<200 do
      var b := new Box(i);
      last := b.GetY();
    end for;
    Console.WriteLine(last);
    return 0;
  end Main;
end Program;
)BZ");
    didNotCrash(r, 0, "abc\n");
    assertNoLeak(r);
}

// CONTROL 2 — a default whose type is CONVERTIBLE but not IDENTICAL to the
// parameter's: `y: double := 5`, the `int` constant widening to `double`
// under §5.1's table. §22.5 requires TYPE COMPATIBILITY, not identity.
//
// WRONG FIX CAUGHT: a fix that demands the default's type be IDENTICAL to
// the parameter's declared type (rather than §5.1-assignable) would reject
// this row. MEASURED on the base and on the fix: this program is admitted
// (rc=0), prints `5` and leaks nothing.
BEZEL_TEST(primary_ctor_default_type_check_10475,
           legal_widening_default_admitted_spec_5_1) {
    auto r = runAot(R"BZ(
module Repro;
public class Box(x: int, y: double := 5)
  public method GetY(): double
    return y;
  end GetY;
end Box;
public class Program
  public static method Main(): int
    var last: double := 0.0;
    for var i in 0..<200 do
      var b := new Box(i);
      last := b.GetY();
    end for;
    Console.WriteLine(last);
    return 0;
  end Main;
end Program;
)BZ");
    didNotCrash(r, 0, "5\n");
    assertNoLeak(r);
}
