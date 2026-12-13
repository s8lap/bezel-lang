// Sema — §14.2 / §14.5 phase 1 / §22.6 / #10450: a §7.4-NARROWED read at an
// INFERRED `where T: notnull` (also `value`, `class`) bound is ADMITTED,
// because the inferred type argument is the read's §22.6 STATIC type — its
// NON-nullable type — and a non-nullable type argument satisfies the bound.
//
// THE RULES.
//
// §14.5 (v0.361), phase 1: "a parameter type that a bare type parameter X
// binds X to the argument's static type".
//
// §22.6 (v0.361), *The argument's static type*: "The argument's static type is
// its type at the call: a read of a binding §7.4 has narrowed non-null is of
// its non-nullable type".
//
// §14.2 (v0.361), the `where`-clause table, row *notnull*: a non-nullable
// type argument satisfies the bound. The bound is checked against the
// INFERRED type argument — the one §14.5 phase 1 binds — so a narrowed read
// (whose inferred type argument is non-nullable) satisfies it, and an
// UN-narrowed nullable read (whose inferred type argument is `int?`) does
// not.
//
// THE ISSUE'S REPRO (MEASURED on the base `r30-c1`): the inference bound the
// bare `X` to the argument's DECLARED type, so the inferred type argument of
// a narrowed `int?` read was `int?` and the §14.2 call-site check refused
// the call with "type argument `int?` does not satisfy the constraint `where
// T: notnull` (§14.2)".
//
// THE SOURCE HALF OF THAT FIX IS ALREADY IN THE TREE — the picked commit
// 21296377f ("fix #10499: a §7.4-narrowed read binds its non-nullable §22.6
// static type at a bare type parameter") carries the §22.6 peel in
// `ExprTC::unifyArgSubst`, which is the ONE place every §14.5 phase-1 binding
// path shares. This file's rows pin the behaviour that fix delivers, and pin
// the ONE binding path that fix did not reach — the §14.5 ref/out exactness
// channel's own type-argument inference
// (`ExprTC::checkGenericRefOutExactUnification`), which builds the call's
// type-argument substitution a SECOND time.
//
// THE GAP THIS ROW PINS (RED ON THE BASE). The ref/out channel built its
// substitution by calling `unifyArgSubst` with NO argument expression, so the
// §22.6 peel did not fire there: the channel bound the DECLARED type (`int?`)
// while the call's own phase-1 inference bound the narrowed read's static
// type (`int`). The two channels therefore DISAGREED about one type
// parameter, and a LEGAL call was refused:
//
//     public static method NN<T>(ref a: T, x: T): int where T: notnull
//     H.NN(ref a, n);      // a: int;  n: int? narrowed non-null
//
// Both bindings are `int` (§22.6: the `ref` argument names the binding's
// DECLARED LOCATION, §22.3, and the narrowed read is of its non-nullable
// type), so §14.5 *Agreement* holds and the `notnull` bound is satisfied by
// the inferred `int`. On the base the channel compared the DECLARED `int?`
// against the `int` and reported a disagreement, so the call was REFUSED.
//
// ORACLE. `runAot`. The accept rows assert that the program COMPILES, RUNS,
// exits 0 and prints the expected value; the reject row asserts the §14.2
// diagnostic and that the program did not run.
//
// THE ROWS.
//
//   * `narrowed_read_at_an_inferred_notnull_bound_beside_a_ref_argument_is_admitted_and_runs`
//     — RED ON THE BASE (the channel's disagreement), green with the fix.
//   * `narrowed_read_satisfies_the_notnull_value_and_class_bounds` — the
//     suite's NAMED BOUNDARY CONTROL 1: the issue's own shape. It is green on
//     the base (the base's source half is already in the tree) and RED under
//     the wrong fix the commit body names (a fix that refuses every narrowed
//     read at a bound, or one that binds the declared type at every
//     position).
//   * `an_un_narrowed_nullable_argument_is_still_refused` — the suite's NAMED
//     BOUNDARY CONTROL 2: the MIRROR. A genuinely nullable argument keeps its
//     declared `int?` type argument and a nullable type argument does not
//     satisfy the `notnull` bound (§14.2), so the call is still refused with
//     the bound's own diagnostic. This row is RED under a plausible wrong
//     fix: one that binds EVERY nullable argument at its non-nullable type.
//
// Cite: spec §14.2 (rows *notnull*, *value*, *class*), §14.5 phase 1 and
// *Agreement*, §22.6 (*The argument's static type*), §22.3, §7.4, v0.361.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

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

// The program ran to completion: it compiled, it exited normally with the
// program's own exit code and the exact expected output, and neither
// AddressSanitizer nor the runtime's §28.9 over-release check fired.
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

}  // namespace

// ── THE RED ROW: the narrowed read at an inferred bound, beside a `ref` ─────
//
// §14.5 phase 1 binds the bare `T` at the by-value position to the narrowed
// read's §22.6 STATIC type (`int`), and the `ref` argument names the binding's
// DECLARED LOCATION (§22.3, §22.6), whose type is `int` too. The two bindings
// AGREE, so §14.5 *Agreement* holds and the inferred `int` satisfies the
// `where T: notnull` bound (§14.2).
//
// MEASURED on the base: REFUSED — "type parameter `T` cannot be bound to both
// `int` and a different type — all arguments for a type parameter must agree,
// and a `ref`/`out` position unifies exactly, with no conversion admitted
// (§14.5)". The ref/out channel had bound the DECLARED `int?` of the narrowed
// read, so the two channels disagreed about `T`.
//
// MEASURED with the fix: ADMITTED, runs, prints `1`.
BEZEL_TEST(sema_narrowed_infer_notnull_bound_10450,
           narrowed_read_at_an_inferred_notnull_bound_beside_a_ref_argument_is_admitted_and_runs) {
    auto r = runAot(R"BZ(
module M;
public class H
  public static method NN<T>(ref a: T, x: T): int where T: notnull
    return 1;
  end NN;
end H;
public class Program
  public static method Run(n: int?)
    var a: int := 41;
    if n <> null then
      Console.WriteLine(H.NN(ref a, n));
    end if;
  end Run;
  public static method Main() Run(41); end Main;
end Program;
)BZ");
    didNotCrash(r, 0, "1\n");
}

// ── THE ISSUE'S OWN SHAPE, AT ALL THREE BOUNDS (BOUNDARY CONTROL 1) ────────
//
// The narrowed nullable local at an inferred `notnull` / `value` / `class`
// bound: the inferred type argument is the read's §22.6 static type, so the
// bound's own table is satisfied.
//
// MEASURED with the fix: ADMITTED, runs, prints `1` for each bound.
//
// MEASURED on the base of THIS LANE's stack: green too — the source half of
// the issue's fix (the picked commit 21296377f) is already in the tree. The
// row is the suite's named boundary control: it is RED under the wrong fix
// the commit body names (a fix that refuses every narrowed read at a bound,
// or one that binds the declared type at every position and so refuses here).
BEZEL_TEST(sema_narrowed_infer_notnull_bound_10450,
           narrowed_read_satisfies_the_notnull_value_and_class_bounds) {
    // §14.2's `notnull` and `value` rows, over a narrowed VALUE-typed read.
    const char* kValueBounds[] = {"notnull", "value"};
    for (const char* bound : kValueBounds) {
        std::string program =
            "module M; "
            "public class H "
            "  public static method NN<T>(x: T): int where T: ";
        program += bound;
        program +=
            " return 1; end NN; "
            "end H; "
            "public class Program "
            "  public static method Run(n: int?) "
            "    if n <> null then Console.WriteLine(H.NN(n)); end if; "
            "  end Run; "
            "  public static method Main() Run(41); end Main; "
            "end Program;";
        auto r = runAot(program);
        didNotCrash(r, 0, "1\n");
    }
    // §14.2's `class` row, over a narrowed CLASS-typed read: the inferred type
    // argument is the read's non-nullable class type, which satisfies the
    // class bound.
    auto rc = runAot(R"BZ(
module M;
public class Dog
  public Name: string;
  public constructor(n: string) Name := n; end constructor;
end Dog;
public class H
  public static method NN<T>(x: T): int where T: class
    return 1;
  end NN;
end H;
public class Program
  public static method Run(d: Dog?)
    if d <> null then Console.WriteLine(H.NN(d)); end if;
  end Run;
  public static method Main() Run(new Dog("d")); end Main;
end Program;
)BZ");
    didNotCrash(rc, 0, "1\n");
}

// ── THE MIRROR: AN UN-NARROWED NULLABLE ARGUMENT IS STILL REFUSED ───────────
//
// The fix narrows the INFERRED type argument of a NARROWED read only. An
// argument that §7.4 has NOT narrowed keeps its declared `int?` type
// argument, and a nullable type argument does not satisfy the `notnull` bound
// (§14.2) — so the call is still refused, with the bound's own diagnostic.
//
// This row is RED under a plausible wrong fix: one that binds EVERY nullable
// argument at its non-nullable type admits this program.
BEZEL_TEST(sema_narrowed_infer_notnull_bound_10450,
           an_un_narrowed_nullable_argument_is_still_refused) {
    auto r = runAot(R"BZ(
module M;
public class H
  public static method NN<T>(x: T): int where T: notnull
    return 1;
  end NN;
end H;
public class Program
  public static method Main()
    var n: int? := null;
    Console.WriteLine(H.NN(n));
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "type argument `int?` does not satisfy the constraint `where T: "
           "notnull` (\xC2\xA7" "14.2)"));
}
