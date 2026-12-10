// fix #8434 (stdlib §4.4 / §4.5, spec §27.1.1 / §27.3 / §5.1, v0.361): the
// COMPARER of `Array<T>.Sort(cmp)` / `Array<T>.Sorted(cmp)` /
// `OwningArray<T>.Sort(cmp)` is the DECLARED formal `(T, T) -> int`.
//
// THE DEFECT. The compiler checked only that the comparer ARGUMENT was a
// function at all — never that it had the formal's TWO parameter slots, nor
// the formal's `int` return slot. So:
//
//   * `a.Sort(lambda(x) => 1)` — a ONE-parameter lambda — compiled clean and
//     RAN, and the sort SILENTLY DID NOTHING (the array came back in its
//     original order: the comparer was called through a two-argument
//     trampoline the one-parameter closure cannot answer).
//   * `a.Sort(lambda(x, y, z) => 1)` — a THREE-parameter lambda — the same.
//   * `a.Sort(lambda(x, y) => "s")` — a comparer whose body returns a
//     `string` where the formal's return slot is `int` — the same.
//   * `a.Sort(cmp)` with `cmp: (int) -> int` — a function VALUE of the wrong
//     arity — the same.
//
// The fix judges the comparer against the formal, with the SAME wording a
// USER call's function-typed parameter is judged with:
//
//   * §27.1.1 ("a value is never usable at a function type with a different
//     number of parameter slots, whatever the slots' types") — the arity
//     case: "the argument `comparer` to call to `Sort` has a type that is
//     not implicitly convertible to the target type (§5.1)".
//   * §27.3 / §27.1.1 — the return slot: a LAMBDA literal is target-typed
//     (§27.4), so its BODY's returned value is what is judged, with the
//     §27.3 body's own sentence ("the lambda body's returned value has a
//     type that is not implicitly convertible to the target type (§5.1)").
//
// The rows below are the issue's own repro first, then the other rejected
// shapes, then the two SPELLINGS the issue names beside it (`Sorted`, and
// the `?.` null-conditional spelling — a DISTINCT AST node, so the `.`
// spelling's arm never saw it).
//
// Every row is RED on the base (the program compiled clean and ran) and
// GREEN with the fix (the program is rejected at compile time, with a real
// source location).

#include <string>

#include "support/aot_result_asserts.hpp"  // failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"         // runAot — AOT + native exec oracle
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

const bezel::Diagnostic* findDiag(const bezel::test::JitResult& r,
                                  const char* needle) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find(needle) != std::string::npos) return &d;
    return nullptr;
}

// §27.1.1's arity case — the house sentence for an argument that does not
// convert to its formal's type, with the stdlib's own parameter name
// (`comparer`, stdlib §4.4) and the member's own name.
constexpr const char* kSortArityNeedle =
    "the argument `comparer` to call to `Sort` has a type that is not "
    "implicitly convertible to the target type (\xc2\xa7""5.1)";
constexpr const char* kSortedArityNeedle =
    "the argument `comparer` to call to `Sorted` has a type that is not "
    "implicitly convertible to the target type (\xc2\xa7""5.1)";
// §27.3's return case — the house sentence for a lambda body's returned
// value that does not convert to the target's return slot.
constexpr const char* kLambdaReturnNeedle =
    "the lambda body's returned value has a type that is not implicitly "
    "convertible to the target type (\xc2\xa7""5.1)";

}  // namespace

// ---------------------------------------------------------------------------
// REJECT 1/6 — the ISSUE'S OWN REPRO: a ONE-parameter comparer lambda.
// Pre-fix: compiled clean and RAN, and the sort silently did nothing.
// ---------------------------------------------------------------------------
BEZEL_TEST(sort_comparer_formal_8434,
           one_parameter_lambda_rejected_spec_27_1_1) {
    auto r = runAot(R"(module M;
public class Program
  public static method Main(): int
    var a: Array<int> := [3, 1, 2];
    a.Sort(lambda(x) => 1);
    return 0;
  end Main;
end Program;
)");
    const auto* d = findDiag(r, kSortArityNeedle);
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// REJECT 2/6 — a THREE-parameter comparer lambda: the formal has exactly
// TWO parameter slots (§27.1.1).
// ---------------------------------------------------------------------------
BEZEL_TEST(sort_comparer_formal_8434,
           three_parameter_lambda_rejected_spec_27_1_1) {
    auto r = runAot(R"(module M;
public class Program
  public static method Main(): int
    var a: Array<int> := [3, 1, 2];
    a.Sort(lambda(x, y, z) => 1);
    return 0;
  end Main;
end Program;
)");
    const auto* d = findDiag(r, kSortArityNeedle);
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// REJECT 3/6 — a comparer whose BODY returns a `string` where the formal's
// return slot is `int` (§27.3 / §27.1.1's covariant return rule).
// ---------------------------------------------------------------------------
BEZEL_TEST(sort_comparer_formal_8434,
           wrong_return_type_rejected_spec_27_3) {
    auto r = runAot(R"(module M;
public class Program
  public static method Main(): int
    var a: Array<int> := [3, 1, 2];
    a.Sort(lambda(x, y) => "s");
    return 0;
  end Main;
end Program;
)");
    const auto* d = findDiag(r, kLambdaReturnNeedle);
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// REJECT 4/6 — a function VALUE of the wrong arity (`(int) -> int` at the
// formal's `(T, T) -> int`): §27.1.1's rule is slot-wise over equal
// parameter counts, and a formed value is judged as a value.
// ---------------------------------------------------------------------------
BEZEL_TEST(sort_comparer_formal_8434,
           wrong_arity_function_value_rejected_spec_27_1_1) {
    auto r = runAot(R"(module M;
public class Program
  public static method Main(): int
    var a: Array<int> := [3, 1, 2];
    var cmp: (int) -> int := lambda(x) => x;
    a.Sort(cmp);
    return 0;
  end Main;
end Program;
)");
    const auto* d = findDiag(r, kSortArityNeedle);
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// REJECT 5/6 — the `Sorted` spelling: the same formal (stdlib §4.4's
// `public method Sorted(comparer: (T, T) -> int): owned Array<T>;`).
// ---------------------------------------------------------------------------
BEZEL_TEST(sort_comparer_formal_8434,
           sorted_one_parameter_lambda_rejected_spec_27_1_1) {
    auto r = runAot(R"(module M;
public class Program
  public static method Main(): int
    var a: Array<int> := [3, 1, 2];
    using var b := a.Sorted(lambda(x) => 1);
    return 0;
  end Main;
end Program;
)");
    const auto* d = findDiag(r, kSortedArityNeedle);
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// REJECT 6/6 — the `?.` spelling: `x?.M` is a DISTINCT AST node
// (`ast::NullCondMemberExpr`), so the `.` spelling's arm never saw it.
// ---------------------------------------------------------------------------
BEZEL_TEST(sort_comparer_formal_8434,
           nullcond_one_parameter_lambda_rejected_spec_27_1_1) {
    auto r = runAot(R"(module M;
public class Program
  public static method Main(): int
    var a: Array<int> := [3, 1, 2];
    var n: Array<int>? := a;
    n?.Sort(lambda(x) => 1);
    return 0;
  end Main;
end Program;
)");
    const auto* d = findDiag(r, kSortArityNeedle);
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}
