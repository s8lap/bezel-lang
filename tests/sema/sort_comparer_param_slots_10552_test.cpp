// fix #10552 (stdlib §4.4 / §4.5, spec §27.1.1 / §27.3 / §27.4 / §5.1,
// v0.361): the COMPARER of `Array<T>.Sort(cmp)` / `Array<T>.Sorted(cmp)` /
// `OwningArray<T>.Sort(cmp)` is the DECLARED formal `(T, T) -> int`, and the
// comparer's OWN DECLARED SLOTS are judged against it.
//
// THE DEFECT. The compiler judged the comparer against the formal on ONE
// slot only — the RETURN slot (the arity check read the slot COUNT). The
// comparer's PARAMETER slots were never read, so a comparer whose
// parameters CONTRADICT the formal's `T` compiled clean and was then
// called through the two-argument trampoline with the WRONG types.
//
// The issue's own repro, verbatim:
//
//   var a: Array<int> := [3, 1, 2];
//   a.Sort(lambda(x: string, y: string) => x.CompareTo(y));
//
// MEASURED on this branch's base under ASan: `bezelc` exited 0 with NO
// diagnostic and the program died with SEGV in the runtime's string compare
// (`bz_str_compare_cp`) — the closure read the two `int` arguments as
// `string`s.
//
// THE USER-CALL TWIN rejects the same lambda:
//
//   Take(f: (int, int) -> int)   // called with lambda(x: string, y: string) => 0
//   -> the argument `f` to call to `Take` is a lambda whose parameter 1 type
//      annotation does not agree with the target function type's parameter slot
//
// So the two disagreed: the comparer's rule was a SECOND, parallel copy of
// the rule, reading only the return slot.
//
// THE RULE. §27.1.1's last paragraph: "the admission of a **lambda
// literal** at a target-typed non-call position … is the one other
// site-typed bridge — the literal, like a formed reference, is typed at
// the site: its body's inferred return type converts to the target's
// return slot under §5.1, while **a written parameter type or return
// ascription is judged as a value's slot under this subsection** (§27.3)".
// So the WRITTEN slots are judged as a value's slots — §27.1.1's variance
// rule — by the SAME house check (`checkAssignable`) that judges a USER
// call's function-typed argument.
//
// The rows below are the issue's own repro first, then the OTHER SPELLINGS
// of a comparer (the `Sorted` copy-form, the `?.` null-conditional form,
// the `OwningArray` twin, a method group, a static method, a generic
// method), then the return-type ASCRIPTION — the second shape of the same
// gap, which the user-call rule judges as well.
//
// Every row is RED on the base: the program compiled clean there (and the
// issue's repro SEGFAULTED), and it is GREEN with the fix — rejected at
// compile time, with a real source location and the house's own sentence.
//
// The ADMITTING TWINS — the comparers the formal admits — are base-green
// controls, so they are NOT gtest rows: they are left for the conformance
// corpus under `<scratch>/probes/corpus-candidates/`, with the deciding
// sentences. The one thing a corpus case cannot express — the ASan/LSan leg
// over a loop — is carried by the codegen suite's single boundary control
// (tests/codegen/sort_comparer_param_slots_10552_test.cpp).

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

// §27.1.1's parameter bullet as a USER call reports it — the house sentence
// for a lambda whose WRITTEN parameter type does not agree with the target
// function type's parameter slot, with the stdlib's own parameter name
// (`comparer`, stdlib §4.4) and the member's own name.
constexpr const char* kLambdaParamNeedle =
    "the argument `comparer` to call to `Sort` is a lambda whose parameter 1 "
    "type annotation does not agree with the target function type's parameter "
    "slot";
constexpr const char* kSortedLambdaParamNeedle =
    "the argument `comparer` to call to `Sorted` is a lambda whose parameter 1 "
    "type annotation does not agree with the target function type's parameter "
    "slot";
// §27.1.1's return bullet as a USER call reports it — the house sentence
// for a lambda whose RETURN-TYPE ASCRIPTION does not agree with the target
// function type's return slot.
constexpr const char* kLambdaAscriptionNeedle =
    "the argument `comparer` to call to `Sort` is a lambda whose return-type "
    "ascription does not agree with the target function type's return slot";
// The house sentence for an argument that does not convert to its formal's
// type — the FORMED value's spelling (a method group, a static method, a
// generic method): §27.6's formation-site check, judged at the target.
constexpr const char* kFormedValueNeedle =
    "the argument `comparer` to call to `Sort` has a type that is not "
    "implicitly convertible to the target type (\xc2\xa7""5.1)";

}  // namespace

// ---------------------------------------------------------------------------
// REJECT 1/7 — THE ISSUE'S OWN REPRO, verbatim. On the base it compiled
// clean and SEGFAULTED at runtime (the closure read the two `int` arguments
// as `string`s).
// ---------------------------------------------------------------------------
BEZEL_TEST(sort_comparer_param_slots_10552,
           issue_repro_rejected_spec_27_1_1) {
    auto r = runAot(R"(module P;
public class Program
  public static method Main(): int
    var a: Array<int> := [3, 1, 2];
    a.Sort(lambda(x: string, y: string) => x.CompareTo(y));
    Console.WriteLine($"{a[0]} {a[1]} {a[2]}");
    return 0;
  end Main;
end Program;
)");
    const auto* d = findDiag(r, kLambdaParamNeedle);
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// REJECT 2/7 — the `Sorted` copy-form: the SAME formal `(T, T) -> int`
// (stdlib §4.4's `public method Sorted(comparer: (T, T) -> int): owned
// Array<T>;`), so the same judgement.
// ---------------------------------------------------------------------------
BEZEL_TEST(sort_comparer_param_slots_10552,
           sorted_spelling_rejected_spec_27_1_1) {
    auto r = runAot(R"(module P;
public class Program
  public static method Main(): int
    var a: Array<int> := [3, 1, 2];
    using var b := a.Sorted(lambda(x: string, y: string) => 0);
    Console.WriteLine($"{b[0]} {b[1]} {b[2]}");
    return 0;
  end Main;
end Program;
)");
    const auto* d = findDiag(r, kSortedLambdaParamNeedle);
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// REJECT 3/7 — the `?.` null-conditional spelling: `x?.M(..)` is a DISTINCT
// AST node (`ast::NullCondMemberExpr`) whose twin is speculative, so a
// diagnostic raised inside the twin would be rolled back. The check runs on
// the call itself, before the twin is built — the same place the `?.`
// spelling's ARITY judgement runs.
// ---------------------------------------------------------------------------
BEZEL_TEST(sort_comparer_param_slots_10552,
           nullcond_spelling_rejected_spec_27_1_1) {
    auto r = runAot(R"(module P;
public class Program
  public static method Main(): int
    var a: Array<int>? := [3, 1, 2];
    a?.Sort(lambda(x: string, y: string) => 0);
    return 0;
  end Main;
end Program;
)");
    const auto* d = findDiag(r, kLambdaParamNeedle);
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// REJECT 4/7 — the `OwningArray<T>` twin (stdlib §4.5's
// `public method Sort(comparer: (T, T) -> int);` — the comparer takes
// borrows of T).
// ---------------------------------------------------------------------------
BEZEL_TEST(sort_comparer_param_slots_10552,
           owning_array_spelling_rejected_spec_27_1_1) {
    auto r = runAot(R"(module P;
public class Dog
end Dog;
public class Program
  public static method Main(): int
    using var a := new OwningArray<Dog>();
    a.Add(new Dog());
    a.Sort(lambda(x: string, y: string) => 0);
    return 0;
  end Main;
end Program;
)");
    const auto* d = findDiag(r, kLambdaParamNeedle);
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// REJECT 5/7 — a METHOD GROUP (a static method reference formed at the
// formal). A formed value is judged as a value: §27.6's formation-site
// check asks whether the target's slot reaches the callee's own slot, and
// `string` does not reach `int`.
// ---------------------------------------------------------------------------
BEZEL_TEST(sort_comparer_param_slots_10552,
           method_group_rejected_spec_27_1_1) {
    auto r = runAot(R"(module P;
public class Program
  public static method Cmp(x: string, y: string): int
    return x.CompareTo(y);
  end Cmp;

  public static method Main(): int
    var a: Array<int> := [3, 1, 2];
    a.Sort(Program.Cmp);
    Console.WriteLine($"{a[0]} {a[1]} {a[2]}");
    return 0;
  end Main;
end Program;
)");
    const auto* d = findDiag(r, kFormedValueNeedle);
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// REJECT 6/7 — a GENERIC METHOD, formed at the formal with an explicit
// type argument. The reference's own signature is `(string, string) -> int`
// whatever the type argument binds, so it does not reach the formal's
// `(int, int) -> int`.
// ---------------------------------------------------------------------------
BEZEL_TEST(sort_comparer_param_slots_10552,
           generic_method_rejected_spec_27_1_1) {
    auto r = runAot(R"(module P;
public class Program
  public static method Cmp<T>(x: string, y: string): int
    return 0;
  end Cmp;

  public static method Main(): int
    var a: Array<int> := [3, 1, 2];
    a.Sort(Program.Cmp<int>);
    Console.WriteLine($"{a[0]} {a[1]} {a[2]}");
    return 0;
  end Main;
end Program;
)");
    const auto* d = findDiag(r, kFormedValueNeedle);
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// REJECT 7/7 — the SECOND SHAPE of the same gap: the RETURN-TYPE
// ASCRIPTION. §27.3's ascription paragraph: "When both a target type and an
// ascription are present, they must agree under §27.1.1's return rule — the
// ascription never bridges a conversion the value itself could not". The
// user-call twin rejects this spelling too:
//
//   Take(lambda(x: int, y: int): long => x)
//   -> the argument `f` to call to `Take` is a lambda whose return-type
//      ascription does not agree with the target function type's return slot
//
// The body here is an `int` (so the comparer's RETURN slot was already
// reachable under §5.1) — only the ASCRIPTION contradicts the formal, which
// is why the return-slot-only judgement missed it.
// ---------------------------------------------------------------------------
BEZEL_TEST(sort_comparer_param_slots_10552,
           return_ascription_rejected_spec_27_1_1) {
    auto r = runAot(R"(module P;
public class Program
  public static method Main(): int
    var a: Array<int> := [3, 1, 2];
    a.Sort(lambda(x: int, y: int): long => 0);
    Console.WriteLine($"{a[0]} {a[1]} {a[2]}");
    return 0;
  end Main;
end Program;
)");
    const auto* d = findDiag(r, kLambdaAscriptionNeedle);
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}
