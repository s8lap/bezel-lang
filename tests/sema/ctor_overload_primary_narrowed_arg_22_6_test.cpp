// fix #10672 (§22.6 *The argument's static type* / §22.7 / §22.10, v0.361):
// a `new` whose target has BOTH a §22.10 PRIMARY constructor and DECLARED
// ones (the COMBINED form) must run the §22.6 winner — and a §7.4-narrowed
// `int?` argument is an `int` argument, so the PRIMARY (`(X: int)`) is exact
// at it and the DECLARED `(x: int?)` only converts.
//
// THE SPEC, IN THE SENTENCES THAT DECIDE IT.
//
// §22.6 *The argument's static type* (v0.361):
//   "**The argument's static type** is its type at the call: a read of a
//    binding §7.4 has narrowed non-null is of its non-nullable type, as
//    §7.11 reads it ..., so a narrowed `d: Dog?` is exact at a `Dog`
//    parameter and converts to an `Animal` or a `Dog?` one — `L(Dog)` beside
//    `L(Animal)` selects the first, and `F(x: T)` beside `F(x: T?)` on a
//    narrowed `T?` argument selects `F(T)`."
// §22.7: a constructor is a candidate at `new C(...)` like any member, and
// §22.6 ranks the candidates.
// §22.10: the PRIMARY is a constructor of the class.
// §7.4: the narrowing is established by a null test in the branches it
// guards, and "from a declaration whose initializer is such an `expr` —
// `var x: T? := expr;`".
//
// So `new Q(n)` with `n: int?` narrowed non-null is a call at `int`: the
// PRIMARY is EXACT and the DECLARED `(x: int?)` needs a conversion, so the
// PRIMARY is the invoked constructor — and it receives the VALUE, not the
// `{i8 hasValue; int}` carrier the read loads.
//
// PRE-FIX BEHAVIOUR (MEASURED on r30-c1 tip 5ab619548 with `build/bezelc`):
// sema's own §22.6 ranking named the PRIMARY for this shape (it publishes
// the answer through `SemaContext::setNewCtorSelection`), but codegen's
// `ctorForArgs` proxy re-derived the choice from the argument's DECLARED
// type — `int?` — and picked the DECLARED `(x: int?)` constructor. The
// program printed `1005|1005|6|1007`; §22.6 requires `5|1005|6|7`.
//
// ROWS. Two, each RED on the base:
//
//   row 1  the issue's own repro program, verbatim in shape: a flow-narrowed
//          `int?` parameter (inside `if n <> null then`), the SAME parameter
//          read OUTSIDE that narrowing (which must still select the DECLARED
//          constructor — an `int?` argument is exact at `(x: int?)`), a plain
//          `int` argument, and an INITIALIZER-narrowed `int?` local.
//   row 2  the initializer narrowing alone, with a NULL `int?` argument as
//          the must-still-select-the-declared control.
//
// The `string?` twin (a narrowed REFERENCE-typed argument) is row 3 below: the
// base ran the DECLARED constructor there too, so it is a third RED-on-base
// shape of the same defect, over a different type kind (a reference has no
// `{i8 hasValue; T}` carrier, so it exercises the SELECTION half of the fix
// without the unwrap half).

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

// The issue's repro: a class with a PRIMARY constructor and a DECLARED body
// constructor whose parameter list differs, called with a §7.4-narrowed
// `int?` argument.
constexpr const char* kProgram =
    "module App; import System; "
    "public class Q(X: int) "
    "  public readonly property V: int := X; "
    "  public constructor(x: int?) this((x ?? 0) + 1000); end constructor; "
    "end Q; "
    "public class Program "
    "  public static method Run(n: int?) "
    "    if n <> null then "
    "      Console.WriteLine(new Q(n).V); "
    "    end if; "
    "    Console.WriteLine(new Q(n).V); "
    "  end Run; "
    "  public static method Main(): int "
    "    Run(5); "
    "    var k: int := 6; Console.WriteLine(new Q(k).V); "
    "    var nn: int? := 7; Console.WriteLine(new Q(nn).V); "
    "    return 0; "
    "  end Main; "
    "end Program; ";

} // namespace

// §22.6 *The argument's static type* (v0.361): the narrowed `n` is an `int`
// at the call, so the PRIMARY `(X: int)` is exact and the DECLARED
// `(x: int?)` only converts — the PRIMARY is the invoked constructor. The
// unnarrowed `n` (the second line) is an `int?` and still selects the
// DECLARED constructor; the plain `int` and the initializer-narrowed `int?`
// follow the same ranking.
//
// Pre-fix output: "1005\n1005\n6\n1007\n" (the DECLARED constructor ran for
// the narrowed arguments too).
BEZEL_TEST(sema_ctor_overload_primary_narrowed_arg_22_6,
           narrowed_nullable_arg_selects_primary_ctor_spec_22_6) {
    auto r = runAot(kProgram);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "5\n1005\n6\n7\n");
}

// §7.4's DECLARATION rule ("from a declaration whose initializer is such an
// `expr` — `var x: T? := expr;`") makes `nn` non-null at the call, so its
// §22.6 static type is `int` and the PRIMARY is exact at it. The NULL
// `int?` argument beside it is NOT narrowed, so it stays exact at the
// DECLARED `(x: int?)` — the must-still-select-the-declared control.
//
// Pre-fix output: "1007\n1000\n" (the DECLARED constructor ran for the
// initializer-narrowed argument).
BEZEL_TEST(sema_ctor_overload_primary_narrowed_arg_22_6,
           initializer_narrowed_nullable_arg_selects_primary_ctor_spec_22_6_7_4) {
    auto r = runAot(
        "module App; import System; "
        "public class Q(X: int) "
        "  public readonly property V: int := X; "
        "  public constructor(x: int?) this((x ?? 0) + 1000); end constructor; "
        "end Q; "
        "public class Program "
        "  public static method Main(): int "
        "    var nn: int? := 7; Console.WriteLine(new Q(nn).V); "
        "    var p: int? := null; Console.WriteLine(new Q(p).V); "
        "    return 0; "
        "  end Main; "
        "end Program; ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "7\n1000\n");
}

// §22.6 *The argument's static type* (v0.361) over a REFERENCE-typed
// argument: the initializer-narrowed `s` is a `string` at the call, so the
// PRIMARY `(W: string)` is exact and the DECLARED `(w: string?)` only
// converts — the PRIMARY is the invoked constructor. This is the same defect
// over a different type kind: a reference has no `{i8 hasValue; T}` carrier,
// so this row exercises the SELECTION half of the fix alone.
//
// Pre-fix output: "declared:x\n" (the DECLARED constructor ran).
BEZEL_TEST(sema_ctor_overload_primary_narrowed_arg_22_6,
           narrowed_reference_arg_selects_primary_ctor_spec_22_6) {
    auto r = runAot(
        "module App; import System; "
        "public class R(W: string) "
        "  public readonly property V: string := W; "
        "  public constructor(w: string?) this(\"declared:\" + (w ?? \"\")); "
        "    end constructor; "
        "end R; "
        "public class Program "
        "  public static method Main(): int "
        "    var s: string? := \"x\"; "
        "    Console.WriteLine(new R(s).V); "
        "    return 0; "
        "  end Main; "
        "end Program; ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "x\n");
}
