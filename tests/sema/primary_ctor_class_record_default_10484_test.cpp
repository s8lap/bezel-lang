// Regression tests for issue #10484 — a CONCRETE CLASS/RECORD default at a
// class primary-constructor parameter typed by a BARE TYPE PARAMETER is
// admitted and read as the wrong value.
//
// THE ISSUE'S REPRO (v0.361, §5.1 / §22.5 / §22.10):
//
//     public record Point(X: int, Y: int);
//     public class Box<T>(x: T, z: T := new Point(3, 4))
//       public method GetZ(): T
//         return z;
//       end GetZ;
//     end Box;
//     // new Box<int>(1) -> GetZ() prints 3
//
// MEASURED on r30-c1 (dd0381abb): the compiler ACCEPTED the declaration
// (rc=0, no diagnostic). At `Box<int>` the RECORD was stored into an `int`
// slot, and reading the slot printed 3 — the record's FIRST FIELD (`X = 3`)
// read as the `int`. A silent type confusion.
//
// THE SITE. §22.10 puts a primary-constructor parameter's `:= Expr` default
// in the class HEADER, and §22.5 *Permitted default-value expressions*
// requires the default-value expression to be "type-compatible with the
// parameter's declared type". §5.1's implicit-conversion list is CLOSED and
// its reference-conversion list names a type parameter only as the SOURCE of
// a conversion ("a type parameter to an interface or class its constraints
// guarantee conformance to") — no row converts a concrete class or record TO
// a bare type parameter. A constraint ADMITS substitutions (§14.2) and
// creates NO conversion, and §3.6 rule 2 type-checks a generic body under
// the WEAKEST assumption its constraints establish — so the default must be
// assignable to EVERY admitted substitution, and a record is not one of them
// under `notnull` (an `int` is admitted too), nor under `value` (an `int` is
// admitted too), nor under `class` (no record is a class), nor under an
// interface or a class bound (a conforming class is admitted too).
//
// WHY THIS IS NOT #10470 AND NOT #10453. #10470 is the same site with a
// concrete PRIMITIVE source (`z: T := 5`) and its gate screens exactly that
// shape. #10453 is the concrete class/record source at a bare type-parameter
// target, but at the FIELD initializer, the AUTO-PROPERTY initializer and
// the OPTIONAL-PARAMETER default sites — not at the §22.10 primary
// -constructor site. So the primary-constructor site is the one site where
// NEITHER gate applied: a class/record source there was still admitted.
//
// THE FIX. The class primary-constructor parameter default site
// (`ExprTC::visitPrimaryCtorDefaults`) now runs the SAME #5469 arm the
// field / auto-property / optional-parameter sites run — the shared
// predicate `ExprTC::sourceIsConcreteClassRecordIntoBareTypeParam` — with
// the #5469 arm's OWN wording ("the type `Point` is not implicitly
// convertible to the type parameter `T` — §5.1 lists no conversion from a
// concrete class or record to a bare type parameter; constrain `T` to the
// class or an interface it implements, or construct the target type
// directly"). One rule, one needle.
//
// ORACLE. `runAot`. Each reject row asserts the rejection AND the #5469
// arm's own wording AND its rule clause AND the site's own phrase ("the
// default value of parameter `z`"), so a row cannot pass on an unrelated
// rejection, and it asserts the reject was a COMPILE-time reject with a real
// location.
//
// The runtime leg the issue measured (the record's first field read out of an
// `int` slot) has nothing left to observe: with the fix the program no
// longer compiles, so there is no run, no stdout and no exit code to
// assert. The two ACCEPT rows below carry the runtime oracle instead.
//
// The two ACCEPT rows are the suite's NAMED BOUNDARY CONTROLS: they are
// green on the base and on the fix, and each is RED under the wrong fix the
// commit body names. They are NOT the #10470 lane's two controls at this
// same site (`z: T := default(T)` and a concrete-typed default in a generic
// class) — those already live in `type_param_default_primary_ctor_10470`.
//
// Cite: spec §5.1 (implicit conversions — the closed list; the
// reference-conversion list), §3.6 rule 2 (a generic body type-checks under
// the weakest assumption its constraints establish), §14.2 (constraints),
// §22.5 (*Permitted default-value expressions*), §22.10 (*Primary
// constructors*), v0.361. Related: #10453 (the same #5469 arm at the
// field / auto-property / optional-parameter sites — the shared predicate),
// #10470 (the primitive-source gate at this same site), #5469 (the arm
// itself, and its wording), #2926 (the §14.1 deferral this arm narrows).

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

// The #5469 arm's own wording — the phrase that names the SOURCE type and
// the type parameter. Distinctive: the #4916 wording for the PRIMITIVE
// sibling arm says "does not implicitly convert to the type parameter", and
// this one says "is not implicitly convertible to the type parameter", so a
// row that pinned only a shared fragment could not tell the two arms apart.
constexpr const char* kClassRecordArmWording =
    "is not implicitly convertible to the type parameter";

// The #5469 arm's rule clause — the §5.1 sentence that decides the shape.
constexpr const char* kClassRecordRuleClause =
    "§5.1 lists no conversion from a concrete class or record to a bare "
    "type parameter";

// The §22.5 site's own `what` — the default value of a PARAMETER. A row
// that pinned only the general arm would also pass on the local-variable
// diagnostic, so the site's own phrase is pinned too.
constexpr const char* kDefaultValueOfParameter = "default value of parameter";

// True when the program was REJECTED at compile time with a real location,
// and one Error diagnostic carries the #5469 arm's wording, its rule clause
// and the site's own phrase.
bool rejectedAtDefaultValueSite(const std::string& program) {
    auto r = runAot(program);
    if (r.ran) return false;
    if (!failedAtCompileTimeWithRealLocation(r)) return false;
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Error) continue;
        if (d.message.find(kClassRecordArmWording) == std::string::npos)
            continue;
        if (d.message.find(kClassRecordRuleClause) == std::string::npos)
            continue;
        if (d.message.find(kDefaultValueOfParameter) == std::string::npos)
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

// THE ISSUE'S OWN REPRO. `class Box<T>(x: T, z: T := new Point(3, 4))` — a
// concrete RECORD default at a bare type-parameter parameter.
//
// MEASURED on the pre-fix compiler (r30-c1, dd0381abb): the program
// compiled clean, and at `Box<int>` the record was stored into an `int`
// slot — the program read the record's FIRST FIELD (3) out of the `int`.
// This row FAILS there (the program is accepted).
BEZEL_TEST(primary_ctor_class_record_default_10484,
           issue_repro_record_default_into_type_param_parameter_rejected_spec_5_1) {
    BEZEL_EXPECT_TRUE(rejectedAtDefaultValueSite(R"BZ(
module Repro;
public record Point(X: int, Y: int);
public class Box<T>(x: T, z: T := new Point(3, 4))
  public method GetZ(): T
    return z;
  end GetZ;
end Box;
public class Program
  public static method Main(): int
    var b := new Box<int>(1);
    Console.WriteLine(b.GetZ());
    return 0;
  end Main;
end Program;
)BZ"));
}

// The SAME shape with the CONSTRAINT `where T: value`. A constraint ADMITS
// substitutions (§14.2); it does not create a conversion (§5.1), and §3.6
// rule 2's "weakest assumption" then requires the default to be assignable
// to EVERY admitted substitution — and under `value` an `int` is admitted
// too, so a record is not one of them. The #5469 arm was never
// constraint-gated (the local-variable site rejects this shape under every
// constraint kind), so this row must reject as well.
//
// MEASURED on the pre-fix compiler: the program compiled clean (constrained
// or not) and at `Box<int>` the record's first field was read as the `int`.
// This row FAILS there.
BEZEL_TEST(primary_ctor_class_record_default_10484,
           constrained_class_primary_ctor_record_default_rejected_spec_5_1) {
    BEZEL_EXPECT_TRUE(rejectedAtDefaultValueSite(R"BZ(
module Repro;
public record Point(X: int, Y: int);
public class Box<T>(x: T, z: T := new Point(3, 4)) where T: value
  public method GetZ(): T
    return z;
  end GetZ;
end Box;
public class Program
  public static method Main(): int
    var b := new Box<int>(1);
    Console.WriteLine(b.GetZ());
    return 0;
  end Main;
end Program;
)BZ"));
}

// A NESTED generic class. §11.6 forbids a nested type from using the
// ENCLOSING type's type parameters, so the nested class declares its OWN
// `U` — and the §22.10 default site is the same site, at the same
// position, for a nested class as for a top-level one.
//
// MEASURED on the pre-fix compiler: the program compiled clean and the
// record's first field was read out of an `int` slot at `Box<int>`. This
// row FAILS there.
BEZEL_TEST(primary_ctor_class_record_default_10484,
           nested_generic_class_primary_ctor_record_default_rejected_spec_5_1) {
    BEZEL_EXPECT_TRUE(rejectedAtDefaultValueSite(R"BZ(
module Repro;
public record Point(X: int, Y: int);
public class Outer
  public class Inner<U>(x: U, z: U := new Point(3, 4))
    public method GetZ(): U
      return z;
    end GetZ;
  end Inner;
end Outer;
public class Program
  public static method Main(): int
    var i := new Outer.Inner<int>(1);
    Console.WriteLine(i.GetZ());
    return 0;
  end Main;
end Program;
)BZ"));
}

// ═════════ Named boundary controls (green on BOTH arms) ═══════════════════
// These two rows are the suite's named controls: each is green on the base
// and on the fix, and each is RED under the wrong fix the commit body names.
// They are NOT the #10470 lane's two controls at this same site.

// CONTROL 1 — a concrete RECORD source at a CONCRETE record target. The
// gate's trigger set is a concrete class/record source at a BARE type
// -parameter TARGET; a concrete target is not in it, and §5.1's identity
// conversion admits the default (§22.5). The program runs the construction
// 200 times so the sanitizer leg has a leak signal.
//
// WRONG FIX CAUGHT: a gate that fired at ANY class/record source (whatever
// the target) would reject this row. MEASURED on the base and on the fix:
// this program is admitted (rc=0), prints `3` and leaks nothing.
BEZEL_TEST(primary_ctor_class_record_default_10484,
           concrete_record_default_at_concrete_target_accepted_spec_22_5) {
    auto r = runAot(R"BZ(
module Repro;
public record Point(X: int, Y: int);
public class Box(x: int, z: Point := new Point(3, 4))
  public method GetZ(): Point
    return z;
  end GetZ;
end Box;
public class Program
  public static method Main(): int
    var last: int := 0;
    for var i in 0..<200 do
      var b := new Box(i);
      last := b.GetZ().X;
    end for;
    Console.WriteLine(last);
    return 0;
  end Main;
end Program;
)BZ");
    didNotCrash(r, 0, "3\n");
    assertNoLeak(r);
}

// CONTROL 2 — a TYPE-PARAMETER source at a bare type-parameter target. The
// gate's trigger set is a CONCRETE class/record SOURCE; a source that is
// itself a type parameter is not in it, so the §14.1 deferral (#2926) keeps
// this shape admitted, exactly as it keeps `z: T := default(T)` admitted
// (the #10470 lane's own control at this site).
//
// WRONG FIX CAUGHT: a gate that fired at ANY source into a bare
// type-parameter target would reject this row. MEASURED on the base and on
// the fix: this program is admitted (rc=0), prints `5` and leaks nothing.
BEZEL_TEST(primary_ctor_class_record_default_10484,
           type_param_source_into_type_param_target_accepted_spec_14_1) {
    auto r = runAot(R"BZ(
module Repro;
public class Box<T>(x: T, z: T := x)
  public method GetZ(): T
    return z;
  end GetZ;
end Box;
public class Program
  public static method Main(): int
    for var i in 0..<200 do
      var b := new Box<int>(5);
      var last: int := b.GetZ();
      if last <> 5 then
        return 1;
      end if;
    end for;
    Console.WriteLine("5");
    return 0;
  end Main;
end Program;
)BZ");
    didNotCrash(r, 0, "5\n");
    assertNoLeak(r);
}
