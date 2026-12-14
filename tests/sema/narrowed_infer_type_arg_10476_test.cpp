// Sema — §14.5 phase 1 / §22.6 / #10476: the INFERRED type argument of a
// §7.4-NARROWED read is the read's §22.6 STATIC TYPE — its NON-nullable
// type — so the call's RESULT type is non-nullable and `var s: int := Same(n)`
// compiles.
//
// THE RULES.
//
// §14.5 (v0.361), phase 1: "a parameter type that is a bare type parameter X
// binds X to the argument's static type".
//
// §22.6 (v0.361), *The argument's static type*: "The argument's static type is
// its type at the call: a read of a binding §7.4 has narrowed non-null is of
// its non-nullable type". So at the bare-`T` position of
//
//     public static method Same<T>(x: T): T
//
// a narrowed read of `n: int?` binds `int`, and the RESULT type — the `T` of
// the return — is substituted at `int`.
//
// THE ISSUE'S REPRO (MEASURED on the base `r30-c1`): the inference bound the
// bare `X` to the argument's DECLARED type, so the inferred type argument was
// `int?`, the result type was `int?`, and the legal program was refused with
// "the initializer for `s` is nullable but the target type is non-nullable
// (§7)".
//
// THE SOURCE HALF OF THAT FIX IS ALREADY IN THE TREE — the picked commit
// 21296377f ("fix #10499: a §7.4-narrowed read binds its non-nullable §22.6
// static type at a bare type parameter") carries the §22.6 peel in
// `ExprTC::unifyArgSubst`, the ONE place every §14.5 phase-1 binding path
// shares. This file's rows pin the behaviour that fix delivers, and pin the
// ONE binding path that fix did not reach — the §14.5 ref/out exactness
// channel's own type-argument inference
// (`ExprTC::checkGenericRefOutExactUnification`), which builds the call's
// type-argument substitution a SECOND time.
//
// THE GAP THIS ROW PINS (RED ON THE BASE). The ref/out channel built its
// substitution by calling `unifyArgSubst` with NO argument expression, so the
// §22.6 peel did not fire there: the channel bound the DECLARED type (`int?`)
// while the call's own phase-1 inference bound the narrowed read's static
// type (`int`). The two channels therefore DISAGREED about one type
// parameter, and a LEGAL call was refused — the call's result type was never
// reached, because the call never type-checked:
//
//     public static method Same<T>(ref a: T, b: T): T
//     var s: int := Same(ref a, n);   // a: int;  n: int? narrowed non-null
//
// Both bindings are `int` (§22.6: the `ref` argument names the binding's
// DECLARED LOCATION, §22.3, and the narrowed read is of its non-nullable
// type), so §14.5 *Agreement* holds. On the base the channel compared the
// DECLARED `int?` against the `int` and reported a disagreement.
//
// ORACLE. `runAot`. The accept rows assert that the program COMPILES, RUNS,
// exits 0 and prints the expected value; the mirror row asserts the §7
// REFUSAL of a non-nullable target — the WITNESS that the result type of an
// un-narrowed nullable argument is NULLABLE.
//
// THE ROWS.
//
//   * `narrowed_read_beside_a_ref_argument_binds_a_non_nullable_result_type`
//     — RED ON THE BASE (the channel's disagreement), green with the fix.
//   * `narrowed_read_binds_a_non_nullable_result_type` — the suite's NAMED
//     BOUNDARY CONTROL 1: the issue's own shape. It is green on the base of
//     THIS LANE's stack (the base's source half is already in the tree) and
//     RED under the wrong fix the commit body names (a fix that binds the
//     declared type at every position, or one that leaves the result type
//     nullable).
//   * `an_un_narrowed_nullable_argument_is_refused_at_a_non_nullable_target` —
//     the suite's NAMED BOUNDARY CONTROL 2: the MIRROR. A genuinely nullable
//     argument keeps its declared `int?` type argument, so the RESULT type is
//     `int?` — and the §7 initializer rule REFUSES that result at a
//     NON-nullable target. The refusal is the WITNESS: a result type that were
//     `int` would be admitted there, so the row can tell the two apart. This
//     row is RED under a plausible wrong fix: one that binds EVERY nullable
//     argument at its non-nullable type turns the result type into `int`, and
//     the program is then ADMITTED.
//
// Cite: spec §14.5 phase 1 and *Agreement*, §22.6 (*The argument's static
// type*), §22.3, §7.4, v0.361.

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

// ── THE RED ROW: the narrowed read's result type, beside a `ref` ────────────
//
// §14.5 phase 1 binds the bare `T` at the by-value position to the narrowed
// read's §22.6 STATIC type (`int`), and the `ref` argument names the
// binding's DECLARED LOCATION (§22.3, §22.6), whose type is `int` too. The
// two bindings AGREE (§14.5 *Agreement*), and the RESULT type — the `T` of
// the return — is substituted at `int`, so the non-nullable target `int` is
// legal.
//
// MEASURED on the base: REFUSED — "type parameter `T` cannot be bound to both
// `int` and a different type — all arguments for a type parameter must agree,
// and a `ref`/`out` position unifies exactly, with no conversion admitted
// (§14.5)". The ref/out channel had bound the DECLARED `int?` of the narrowed
// read, so the two channels disagreed about `T`.
//
// MEASURED with the fix: ADMITTED, runs, prints `41` — the non-nullable
// result.
BEZEL_TEST(sema_narrowed_infer_type_arg_10476,
           narrowed_read_beside_a_ref_argument_binds_a_non_nullable_result_type) {
    auto r = runAot(R"BZ(
module M;
public class Two
  public static method Same<T>(ref a: T, b: T): T return b; end Same;
end Two;
public class Program
  public static method Run(n: int?)
    var a: int := 41;
    if n <> null then
      var s: int := Two.Same(ref a, n);
      Console.WriteLine(s);
    end if;
  end Run;
  public static method Main() Run(41); end Main;
end Program;
)BZ");
    didNotCrash(r, 0, "41\n");
}

// ── THE ISSUE'S OWN SHAPE (BOUNDARY CONTROL 1) ──────────────────────────────
//
// The narrowed nullable local at a bare `T` parameter: the inferred type
// argument is the read's §22.6 static type (`int`), so the call's RESULT type
// is `int` and the non-nullable target `int` is legal.
//
// MEASURED with the fix: ADMITTED, runs, prints `3`.
//
// MEASURED on the base of THIS LANE's stack: green too — the source half of
// the issue's fix (the picked commit 21296377f) is already in the tree. The
// row is the suite's named boundary control: it is RED under the wrong fix
// the commit body names (a fix that binds the declared type at every
// position, or one that leaves the result type nullable).
BEZEL_TEST(sema_narrowed_infer_type_arg_10476,
           narrowed_read_binds_a_non_nullable_result_type) {
    auto r = runAot(R"BZ(
module M;
public class S
  public static method Same<T>(x: T): T return x; end Same;
end S;
public class Program
  public static method Run(n: int?)
    if n <> null then
      var s: int := S.Same(n);
      Console.WriteLine(s);
    end if;
  end Run;
  public static method Main() Run(3); end Main;
end Program;
)BZ");
    didNotCrash(r, 0, "3\n");
}

// ── THE MIRROR: AN UN-NARROWED NULLABLE ARGUMENT BINDS A NULLABLE RESULT ───
//
// The fix narrows the INFERRED type argument of a NARROWED read only. An
// argument that §7.4 has NOT narrowed keeps its declared `int?` type
// argument, so the RESULT type is `int?`.
//
// THE WITNESS IS A §7 REFUSAL, NOT A RUNTIME VALUE. §7 (v0.361) refuses an
// initializer whose type is nullable when the TARGET type is non-nullable,
// and the result of the call above is `int?`, so
//
//     var n: int? := null;
//     var s: int := S.Same(n);
//
// is REFUSED — "the initializer for `s` is nullable but the target type is
// non-nullable (§7)". A result type that were `int` would be ADMITTED there.
//
// A row that assigned the result to a NULLABLE target (`var s: int? := …`)
// would NOT witness the result type at all: the program compiles either way,
// a non-nullable result is not refused at a nullable target, and the row
// observes a RUNTIME value that carries the null flag under both fixes.
// (This suite's first BOUNDARY CONTROL 2 was that shape, and the
// r46-rev-10450 review's finding F-1 measured it: it stayed GREEN under the
// wrong fix its commit body named, and the body's sentence described a
// program the row did not have.)
//
// MEASURED with the fix: REFUSED with the §7 diagnostic above.
//
// This row is RED under a plausible wrong fix: one that binds EVERY nullable
// argument at its non-nullable type turns the RESULT type into `int`, and the
// program is then ADMITTED.
BEZEL_TEST(sema_narrowed_infer_type_arg_10476,
           an_un_narrowed_nullable_argument_is_refused_at_a_non_nullable_target) {
    auto r = runAot(R"BZ(
module M;
public class S
  public static method Same<T>(x: T): T return x; end Same;
end S;
public class Program
  public static method Main()
    var n: int? := null;
    var s: int := S.Same(n);
    Console.WriteLine(s);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "the initializer for `s` is nullable but the target type is "
           "non-nullable (\xC2\xA7" "7)"));
}
