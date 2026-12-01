// Regression test for issue #9956 (§14.5 phase 1 / §22.6 / §5.1, v0.361).
//
// Bug: a call to a generic method whose type parameter appears only INSIDE a
// function-typed parameter slot drew a SPURIOUS §5.1 "not implicitly
// convertible to the target type" error at the CALL SITE — before the
// §28.14 call-bounded diagnostics the same program really has, and at the
// call site rather than at the declaration that causes them.
//
// THE BUG. §14.5 phase 1 puts the conversions "afterward, argument by
// argument, at the §22.6 applicability check against the substituted
// signature", and §22.6 step 3 runs "applicability over the (substituted)
// signatures". The compiler inferred the type argument (`T := int` for
// `Reverse<T>(cmp: (T, T) -> int)`) and substituted it into the call's
// RETURN type — but the per-argument §5.1 check (`checkCallArity` →
// `checkArgsAgainstParams`) substituted only the EXPLICIT type-argument list
// (fix #4325's `explicitSubst`). The argument was therefore compared against
// the UNSUBSTITUTED `(T, T) -> int`, and §27.1.1's function-value slot
// comparison has no deferral for a target slot that still names a type
// parameter: the slot comparison failed and the call site drew the
// conversion error.
//
// THE FIX. `typeCall` publishes the INFERRED type-argument binding and
// `checkArgsAgainstParams` substitutes it into each parameter's declared type
// before the §5.1 check, so the check runs against the substituted
// signature (fix #8625 did the same for a collection-literal element; this
// closes the general per-argument half).
//
// CORRECT BEHAVIOR. The repro still has TWO real errors — the §28.14
// call-bounded parameter diagnostics, one per declaration — and no third.
// The two controls below pin that the §5.1 check itself is untouched: a
// lambda at a BARE type parameter and a SHADOWING method type parameter are
// still rejected with the same diagnostics they carried before the fix. The
// other controls (non-generic, arity, return-slot mismatches) moved to the
// conformance corpus (gtest boundary-control cap, review-contract §2).

#include "support/aot_result_asserts.hpp"  // diagnosticMessageCount
#include "support/aot_support.hpp"  // runAot
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::diagnosticMessageCount;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

#include <string>

// ════════ The #9956 regression case ════════════════════════════════════════

// The issue's verbatim repro.
//
// BEFORE the fix this produced THREE errors:
//   1. (spurious) "the argument `cmp` to call to `Reverse` has a type that is
//      not implicitly convertible to the target type (§5.1)" — at 15:30, the
//      CALL SITE
//   2. (correct) "parameter `key` is call-bounded; declare it `scoped` to
//      store it (§28.14, v0.177)" — at 5:12, the declaration
//   3. (correct) "parameter `cmp` is call-bounded; declare it `scoped` to
//      store it (§28.14, v0.177)" — at 9:12, the declaration
//
// AFTER the fix, only (2) and (3) are produced: ONE diagnostic per real
// cause, at the declaration that causes it, and no conversion error the
// program does not have.
BEZEL_TEST(inferred_type_arg_function_slot_9956,
           nested_generic_call_draws_only_the_call_bounded_declarations) {
    auto r = runAot(R"BZ(
module Probe.NestedGeneric;

public static class Compare
  public static method By<T, K>(key: (T) -> K): (T, T) -> int where K: IComparable<K>
    return lambda(a, b) => key(a).CompareTo(key(b));
  end By;

  public static method Reverse<T>(cmp: (T, T) -> int): (T, T) -> int
    return lambda(a, b) => cmp(b, a);
  end Reverse;
end Compare;

public class Program
  public static method Main()
    var c := Compare.Reverse(Compare.By<int, int>(lambda(p) => p));
    Console.WriteLine($"{c(1, 2)}");
  end Main;
end Program;
)BZ");
    // The program IS rejected — the two §28.14 call-bounded parameters are a
    // real defect in it.
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    // ... by the §28.14 diagnostics, one per declaration.
    BEZEL_EXPECT_EQ(diagnosticMessageCount(r, "is call-bounded"), 2);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "parameter `key` is call-bounded"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "parameter `cmp` is call-bounded"));
    // ... and by NOTHING else. The spurious conversion error the call site
    // drew before the fix is ABSENT — the substituted signature
    // `(int, int) -> int` admits the `(int, int) -> int` argument.
    BEZEL_EXPECT_EQ(
        diagnosticMessageCount(r, "not implicitly convertible to the target type"),
        0);
}

// ════════ Control: the same call, without the §28.14 defect ═══════════════

// The SAME §14.5 phase-1 inference, but the function-typed parameter is
// INVOKED rather than captured into a returned closure — so there is no
// §28.14 defect and the program is well-typed.
//
// BEFORE the fix this was REJECTED with the same spurious §5.1 error; after
// the fix it compiles and runs. The value printed pins that the substituted
// signature is the one the call is checked against.
BEZEL_TEST(inferred_type_arg_function_slot_9956,
           inferred_function_slot_argument_is_admitted_spec_14_5_phase_1) {
    auto r = runAot(R"BZ(
module M;
public static class C
  public static method Rev<T>(cmp: (T, T) -> int, a: T, b: T): int
    return cmp(b, a);
  end Rev;
end C;
public class Program
  public static method Main()
    var f: (int, int) -> int := lambda(x, y) => y - x;
    Console.WriteLine($"{C.Rev(f, 1, 2)}");
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("-1\n"));
}

// ════════ Control: a lambda at a BARE type parameter is still rejected ════

// §14.5 phase 1 binds a BARE type parameter to the argument's static type,
// but a lambda literal is phase 2 — it is TARGET-TYPED, not
// self-determined — so the inference never determines the type argument and
// the call is still rejected. The fix leaves a bare type parameter
// unsubstituted, so it never judges a lambda against its own inferred type.
BEZEL_TEST(inferred_type_arg_function_slot_9956,
           lambda_at_a_bare_type_parameter_still_rejected_control_spec_14_5) {
    auto r = runAot(R"BZ(
module M;
public static class C
  public static method Take<T>(x: T): int
    return 0;
  end Take;
end C;
public class Program
  public static method Main()
    Console.WriteLine($"{C.Take(lambda(v) => 1)}");
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "the argument `x` to call to `Take` has a type that is not "
           "implicitly convertible to the target type"));
}

// ════════ Control: a SHADOWING method type parameter is still rejected ════

// A method type parameter that SHADOWS its receiver class's same-named one
// is a bare type parameter of the callee too, and #4915 keeps that call
// REJECTED: "Excluding the name keeps the pre-#4915 reject, which is
// spurious for a shadowing method but never an unsound accept" — codegen's
// substitution maps are keyed by name and cannot bind both `T`s (#4862), so
// accepting it measured an IR-verifier abort and a silent wrong value.
//
// The fix's bare-type-parameter carve-out looks the name up in the CALLEE's
// own generic parameters (not in the free set, which has the receiver
// class's same-spelled parameter erased), so the substitution never reaches
// this call.
BEZEL_TEST(inferred_type_arg_function_slot_9956,
           shadowing_method_type_parameter_still_rejected_control_spec_14_1) {
    auto r = runAot(R"BZ(
module M;
public class Box<T>
  public method Id<T>(x: T): T
    return x;
  end Id;
  public method Go(): int
    return this.Id(5) + 1;
  end Go;
end Box;
public class Program
  public static method Main(): int
    var b := new Box<string>();
    Console.WriteLine(b.Go());
    return 0;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    // The §14.1 shadowing DECLARATION error ...
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "reuses the name of a type parameter of enclosing type `Box`"));
    // ... and the call site's §5.1 rejection, with the same wording as
    // before the fix.
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "the argument `x` to call to `Id` has a type that is not "
           "implicitly convertible to the target type"));
}
