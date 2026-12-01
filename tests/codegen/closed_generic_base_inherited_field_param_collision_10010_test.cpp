// fix #10010 / §14.1 "Generic declarations" + §12.1 "Members are non-virtual
// by default" (a base clause is an instantiation site; the inherited field's
// layout is the instantiation's), v0.361.
//
// An inherited field of a CLOSED generic base (`class C: A<string>`) is read
// at the ERASED / wrong layout when the READER's own in-scope type parameter
// is spelled like the base's parameter (`T`).
//
// The layout machinery keys type-parameter bindings by PARAMETER NAME in ONE
// flat map. #9977 fixed the READER side for a NON-generic subclass whose
// property accessor reads an inherited field: the accessor body is lowered
// under the OWNER's own substitution, and the ancestor's map does not name the
// owner's own parameters, so the two maps are MERGED — with the rule "a name
// the ambient map already binds is left alone".
//
// That rule is wrong when the ambient binding of that spelling belongs to a
// DIFFERENT type parameter. The flat map cannot tell the base's own `T` from
// the reader's own `T` (a method's `<T>`, or the enclosing class's `T`), so
// the ambient binding won, the base's `T` was never bound to `string`, and
// `classStruct(A)` built the base's layout at the READER's argument
// (`A<int>`) instead of the base's own (`A<string>`) — the inherited field
// sits at a DIFFERENT byte offset in the object, so the read returned the
// neighbouring field's bytes. A wrong ANSWER, not a crash.
//
// MEASURED on the base (r30-c1), the issue's repro (`BEZEL_DUMP_IR=1`):
//
//     %"class.A$spec0" = type { ptr, i8, ptr, i32 }   <- A<string>
//     %"class.A$spec1" = type { ptr, i8, i32, i32 }   <- A<int>
//     %"class.C$spec0" = type { ptr, i8, ptr, i32 }   <- the OBJECT's layout
//
//   * the object was allocated at the CLOSED layout (`a_t` at byte 16, `a_i` at
//     byte 24);
//   * the reader (`Use<T>(c: C)`, inlined at its call site) GEP'd
//     `%"class.A$spec1"` — `A<int>` — and read `a_i` at that struct's index 3,
//     which is `a_t`'s POINTER slot: the program printed `2462560` where `10`
//     was expected.
//
// Renaming the reader's type parameter (`T` -> `U`) printed the expected
// output, which is the signature of a NAME-SCOPE collision rather than a
// layout-width bug.
//
// The fix: in the reader-side merge, the ancestor's binding WINS over an
// ambient binding of the same spelling — `computeAncestorGenericSubst` binds
// the ancestor's OWN parameters, and those describe the CLOSED instantiation
// the field's storage was laid out at. The merge's purpose is untouched: the
// owner's own parameters, which the ancestor's map does not name, are kept.
//
// Rows: the issue's literal repro (stdout), the same shape under the checked
// oracle with generated-code AddressSanitizer over 200 iterations (the wrong
// offset reads a POINTER's low half, which is not stable across runs, so the
// value — not merely the exit code — is the oracle), and the qualified-read
// twin (`this.a_i` read from an inlined accessor — `fieldAddr`, the sibling
// of the bare-identifier `implicitFieldAddr` the issue's repro exercises).
//
// The renamed-parameter control (the readers' type parameter spelled `U`, the
// shape that was already correct on the base) is NOT a gtest row — it is
// green without the fix — and lives with the corpus candidates at
// /var/tmp/bezel-scratch/r44-m29-10010/probes/corpus-candidates/.
//
// per §14.1, §12.1 (v0.361)

#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"          // runAot / runAotChecked
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The issue's literal repro: a generic base with a `T`-typed field and an
// `int` field AFTER it; a NON-generic subclass that closes it at `string`; a
// GENERIC subclass that closes it at `string` too while declaring its own `T`;
// and readers whose OWN type parameter is spelled `T`.
const char* kIssueRepro =
    "module P5; "
    "public class A<T> "
    "  protected a_t: T; "
    "  protected a_i: int := 10; "
    "  public constructor(t: T) a_t := t; end constructor; "
    "end A; "
    "public class C: A<string> "
    "  public constructor(t: string) base(t); end constructor; "
    "  public property CI: int => a_i; "
    "  public method G<T>(x: T): int => a_i; "
    "  public method H<T>(x: T): int => this.a_i + CI; "
    "end C; "
    "public class D<T>: A<string> "
    "  protected d_t: T; "
    "  public constructor(t: T) base(\"dd\"); d_t := t; end constructor; "
    "  public property DI: int => a_i; "
    "  public method DM(): int => a_i; "
    "end D; "
    "public class Program "
    "  public static method Use<T>(c: C, x: T): int => c.CI; "
    "  public static method Use2<T>(d: D<T>): int => d.DI + d.DM(); "
    "  public static method Main() "
    "    using var c := new C(\"x\"); "
    "    Console.WriteLine(c.G<int>(5).ToString()); "
    "    Console.WriteLine(c.H<double>(5.0).ToString()); "
    "    Console.WriteLine(Use<int>(c, 3).ToString()); "
    "    Console.WriteLine(Use<bool>(c, true).ToString()); "
    "    using var d := new D<int>(4); "
    "    Console.WriteLine(d.DI.ToString()); "
    "    Console.WriteLine(Use2<int>(d).ToString()); "
    "  end Main; "
    "end Program; ";

// The qualified-read twin: the same closed generic base, but the inherited
// field is read through the `this.` spelling from an ACCESSOR body that is
// INLINED at a generic reader's call site — the `fieldAddr` sibling of the
// bare-identifier read the issue's repro exercises. The reader's own
// parameter is spelled `T` here too.
const char* kQualifiedRepro =
    "module Q; "
    "public class A<T> "
    "  protected a_t: T; "
    "  protected a_i: int := 10; "
    "  public constructor(t: T) a_t := t; end constructor; "
    "end A; "
    "public class C: A<string> "
    "  public constructor(t: string) base(t); end constructor; "
    "  public property PI: int => this.a_i; "
    "end C; "
    "public class Program "
    "  public static method Use<T>(c: C, x: T): int => c.PI; "
    "  public static method Main() "
    "    using var c := new C(\"x\"); "
    "    Console.WriteLine(Use<int>(c, 3).ToString()); "
    "  end Main; "
    "end Program; ";

}  // namespace

// ===========================================================================
// The issue's literal repro. The inherited `a_i` of the closed base
// `A<string>` must read 10 in every reader — the bare-identifier read from an
// inlined accessor (`c.CI`), the same read through a GENERIC subclass
// (`d.DI`), and the reader whose own type parameter is spelled `T`
// (`Use<int>`, `Use<bool>`, `Use2<int>`).
// ===========================================================================
BEZEL_TEST(closed_generic_base_inherited_field_param_collision_10010,
           issue_repro_reader_param_spelled_like_the_base_param) {
    auto r = runAot(kIssueRepro);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "10\n20\n10\n10\n10\n20\n");
}

// ===========================================================================
// The same shape under the checked oracle — generated-code AddressSanitizer
// plus the leak check — over 200 iterations. The wrong offset reads a
// POINTER's low half, which is neither 10 nor stable across runs, so the
// VALUE is the oracle: each of the six reads is scored, and a wrong one
// scores 1000 instead of its weight.
// ===========================================================================
BEZEL_TEST(closed_generic_base_inherited_field_param_collision_10010,
           issue_repro_checked_asan_200x_iterations) {
    auto r = runAotChecked(
        "module P5; "
        "public class A<T> "
        "  protected a_t: T; "
        "  protected a_i: int := 10; "
        "  public constructor(t: T) a_t := t; end constructor; "
        "end A; "
        "public class C: A<string> "
        "  public constructor(t: string) base(t); end constructor; "
        "  public property CI: int => a_i; "
        "  public method G<T>(x: T): int => a_i; "
        "  public method H<T>(x: T): int => this.a_i + CI; "
        "end C; "
        "public class D<T>: A<string> "
        "  protected d_t: T; "
        "  public constructor(t: T) base(\"dd\"); d_t := t; end constructor; "
        "  public property DI: int => a_i; "
        "  public method DM(): int => a_i; "
        "end D; "
        "public class Program "
        "  public static method Use<T>(c: C, x: T): int => c.CI; "
        "  public static method Use2<T>(d: D<T>): int => d.DI + d.DM(); "
        "  public static method Main(): int "
        "    var acc := 0; "
        "    for var i in 1..200 do "
        "      using var c := new C(\"x\"); "
        "      if c.G<int>(5) = 10 then acc := acc + 1; else acc := acc + 1000; end if; "
        "      if c.H<double>(5.0) = 20 then acc := acc + 2; else acc := acc + 1000; end if; "
        "      if Use<int>(c, 3) = 10 then acc := acc + 4; else acc := acc + 1000; end if; "
        "      if Use<bool>(c, true) = 10 then acc := acc + 8; else acc := acc + 1000; end if; "
        "      using var d := new D<int>(4); "
        "      if d.DI = 10 then acc := acc + 16; else acc := acc + 1000; end if; "
        "      if Use2<int>(d) = 20 then acc := acc + 32; else acc := acc + 1000; end if; "
        "    end for; "
        "    return acc - 12600; "
        "  end Main; "
        "end Program; ");
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    // per iteration 1 + 2 + 4 + 8 + 16 + 32 = 63; 200 iterations = 12600.
    BEZEL_EXPECT_EQ(r.exitCode, 0);
}

// ===========================================================================
// The qualified-read twin: the inherited field read through `this.` from an
// accessor body INLINED at a generic reader's call site — the `fieldAddr`
// sibling of the bare-identifier read the issue's repro exercises. Same
// collision, same wrong offset.
// ===========================================================================
BEZEL_TEST(closed_generic_base_inherited_field_param_collision_10010,
           qualified_this_read_from_an_inlined_accessor) {
    auto r = runAot(kQualifiedRepro);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "10\n");
}
