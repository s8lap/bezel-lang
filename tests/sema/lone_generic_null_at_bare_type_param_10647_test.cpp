// Regression tests for issue #10647 — §14.5 "An argument that bound nothing
// is still checked" / §22.6 / §5.1 / §7 (v0.362).
//
// THE DEFECT. §14.5 (v0.362), *Type-argument inference for generic methods*,
// "An argument that bound nothing is still checked": "An argument that
// contributed no binding — a bare `null`, a collection literal, and the
// default value of an omitted optional parameter — neither blocks inference
// nor escapes the check: it is checked at the §22.6 applicability check
// against the substituted signature, like any other argument, once the phases
// above have bound the type parameters its position names."
//
// A bare `null` at a bare `p: T` whose `T` ANOTHER argument binds to a
// NON-NULLABLE class is exactly that shape: `xs: Array<Animal>` binds
// `T := Animal`, the substituted signature's parameter is `p: Animal`, and
// §5.1/§7 admit no conversion from `null` to a non-nullable class. The call
// is an ERROR.
//
// MEASURED on the base (`r30-c1`): the issue's own repro COMPILED, and at
// run time it SEGV'd — "AddressSanitizer: SEGV on unknown address
// 0x000000000010" — because the non-nullable `Animal` the call returned held
// `null`. The same call with a second, non-generic overload is REJECTED by
// the #10511 / #8682 / #10455 series, which substitutes the inferred binding
// into the candidate's parameter type before it judges the argument; the
// LONE-generic path did not, so the two forms disagreed and the lone one was
// the unsound one.
//
// THE FIX (`src/sema/ExprTypecheck_Calls.cpp`, `ExprTC::checkArgsAgainstParams`)
// runs the same post-substitution check on the lone-generic path: an argument
// that contributed NO BINDING is checked against the SUBSTITUTED parameter
// type, so the bare-type-parameter deferral (fix #9956) no longer covers it.
//
// ORACLE. `runAot`. Each row asserts that the program is REJECTED at compile
// time, with the §7 diagnostic on the argument the substituted signature does
// not admit, at a real source location — and that no sanitizer report can
// name the program, which never ran.

#include <string>

#include "support/aot_result_asserts.hpp"  // diagnosticMessageCount
#include "support/aot_support.hpp"  // runAot
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::checkedToolchainSkipped;
using bezel::test::diagnosticMessageContains;
using bezel::test::diagnosticMessageCount;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program is REJECTED at compile time — it never runs — with the §7
// diagnostic on the argument the substituted signature does not admit, at a
// real location, and with no sanitizer report naming it.
void rejectedWithNullableArgument(const JitResult& r, const char* needle) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, needle));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    // The program never ran, so no sanitizer report can name it. On the BASE
    // it DID run, and the SEGV/LSan report is in the diagnostic text — which
    // is what makes this row RED without the fix.
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

const char* kAnimal =
    "public class Animal "
    "  public Name: string; "
    "  public constructor(n: string) Name := n; end constructor; "
    "end Animal; ";

}  // namespace

// ════════ The #10647 regression case ════════════════════════════════════════

// The issue's verbatim repro: a bare `null` at a bare `p: T` whose `T` the
// `Array<Animal>` argument binds to the NON-NULLABLE class `Animal`.
//
// BEFORE the fix this COMPILED and SEGV'd at run time (the non-nullable
// `Animal` the call returned held `null`); AFTER the fix the call is the
// §14.5 / §7 error it has to be.
BEZEL_TEST(lone_generic_null_at_bare_type_param_10647,
           issue_repro_null_at_bare_type_param_is_rejected) {
    auto r = runAot(R"BZ(
module P;
public class Animal
  public Name: string;
  public constructor(n: string) Name := n; end constructor;
end Animal;
public static class Q
  public static method F<T>(xs: Array<T>, p: T): T return p; end F;
end Q;
public class Program
  public static method Main()
    var xs: Array<Animal> := [new Animal("a")];
    var a := Q.F(xs, null);
    Console.WriteLine(a.Name);
  end Main;
end Program;
)BZ");
    rejectedWithNullableArgument(
        r, "the argument `p` to call to `F` is nullable but the target type "
           "is non-nullable (§7)");
}

// ════════ The same shape at a primitive binding ══════════════════════════════

// `T := int` — §5.1 admits no conversion from `null` to an `int` either, so
// the same call is an error.
//
// BEFORE the fix this COMPILED and reached the code generator, which ABORTED
// ("Function return type does not match operand type of return inst! …
// codegen error: IR verification failed") — a compiler crash, not a clean
// diagnostic. AFTER the fix it is the §7 error, at the call site.
BEZEL_TEST(lone_generic_null_at_bare_type_param_10647,
           null_at_a_bare_type_param_bound_to_int_is_rejected) {
    auto r = runAot(R"BZ(
module P;
public static class Q
  public static method F<T>(xs: Array<T>, p: T): T return p; end F;
end Q;
public class Program
  public static method Main()
    var xs: Array<int> := [1];
    var a := Q.F(xs, null);
    Console.WriteLine(a);
  end Main;
end Program;
)BZ");
    rejectedWithNullableArgument(
        r, "the argument `p` to call to `F` is nullable but the target type "
           "is non-nullable (§7)");
}

// ════════ The same shape at an INSTANCE method ═══════════════════════════════

// The lone-generic INSTANCE method is the same path as the static one (the
// receiver contributes no type argument), so the same call is the same error.
//
// BEFORE the fix this COMPILED and SEGV'd at run time.
BEZEL_TEST(lone_generic_null_at_bare_type_param_10647,
           null_at_a_bare_type_param_in_an_instance_method_is_rejected) {
    auto r = runAot(R"BZ(
module P;
public class Animal
  public Name: string;
  public constructor(n: string) Name := n; end constructor;
end Animal;
public class Q
  public method F<T>(xs: Array<T>, p: T): T return p; end F;
end Q;
public class Program
  public static method Main()
    var xs: Array<Animal> := [new Animal("a")];
    var q := new Q();
    var a := q.F(xs, null);
    Console.WriteLine(a.Name);
  end Main;
end Program;
)BZ");
    rejectedWithNullableArgument(
        r, "the argument `p` to call to `F` is nullable but the target type "
           "is non-nullable (§7)");
}

// ════════ The same shape with TWO type parameters ═══════════════════════════

// Two type parameters, the second one bound by another argument: `T := Animal`
// and `U := Dog`. The bare `p: T` is still substituted to `Animal`, so the
// `null` is still the §7 error.
//
// BEFORE the fix this COMPILED and SEGV'd at run time.
BEZEL_TEST(lone_generic_null_at_bare_type_param_10647,
           null_at_a_bare_type_param_with_two_type_parameters_is_rejected) {
    auto r = runAot(R"BZ(
module P;
public class Animal
  public Name: string;
  public constructor(n: string) Name := n; end constructor;
end Animal;
public class Dog: Animal
  public constructor(n: string) base(n); end constructor;
end Dog;
public static class Q
  public static method F<T, U>(xs: Array<T>, ys: Array<U>, p: T): T
    return p;
  end F;
end Q;
public class Program
  public static method Main()
    var xs: Array<Animal> := [new Animal("a")];
    var ys: Array<Dog> := [new Dog("d")];
    var a := Q.F(xs, ys, null);
    Console.WriteLine(a.Name);
  end Main;
end Program;
)BZ");
    rejectedWithNullableArgument(
        r, "the argument `p` to call to `F` is nullable but the target type "
           "is non-nullable (§7)");
}

// ════════ The OMITTED-DEFAULT form of the same rule ═════════════════════════

// §14.5 names the third of its three arguments that bound nothing: "the
// default value of an omitted optional parameter". Here `p: T := null` is
// omitted, so the DEFAULT `null` is the argument — and §14.5 checks it
// against the substituted signature (`p: Animal`), like any other argument.
//
// BEFORE the fix this COMPILED and SEGV'd at run time (the omitted default
// `null` was stored into the non-nullable `Animal` slot); AFTER the fix it is
// the §7 error.
BEZEL_TEST(lone_generic_null_at_bare_type_param_10647,
           omitted_default_at_a_bare_type_param_is_rejected) {
    auto r = runAot(R"BZ(
module P;
public class Animal
  public Name: string;
  public constructor(n: string) Name := n; end constructor;
end Animal;
public static class Q
  public static method F<T>(xs: Array<T>, p: T := null): T return p; end F;
end Q;
public class Program
  public static method Main()
    var xs: Array<Animal> := [new Animal("a")];
    var a := Q.F(xs);
    Console.WriteLine(a.Name);
  end Main;
end Program;
)BZ");
    rejectedWithNullableArgument(
        r, "the default value of parameter `p` to call to `F` is nullable but "
           "the target type is non-nullable (§7)");
}

// ════════ The BOUNDARY CONTROL: a NULLABLE binding stays admitted ═══════════

// §14.5's rule is about the argument that BOUND NOTHING. A `null` at a
// `p: T` whose `T` is bound to a NULLABLE class (`Animal?`) is admissible:
// the substituted parameter is `p: Animal?`, and §5.1's nullable conversion
// admits `null` at a nullable target (§7). The call must still RUN, and the
// value it returns must still be the `null` that was passed.
//
// This row is GREEN on the BASE as well as on the tip: it is the suite's ONE
// named boundary control. It goes RED under a wrong fix that (a) rejected the
// nullable binding, or (b) substituted the binding without the nullability
// and so refused the `null` at `Animal?`.
//
// WHY IT LOOPS 200 TIMES. The call is repeated 200× inside the program, so a
// leak or a use-after-free in the substituted-signature path is not a
// one-shot accident the sanitizer can miss (CLAUDE.md, *Test and oracle
// rules*: "one-shot leak repros (loop 50–500×)"), and the row asserts
// LeakSanitizer counted nothing.
//
// WHY IT READS THE DATA. The row prints the number of `null`s the call
// returned AND the array's own contents, so a fix that substituted the wrong
// binding (or dropped the argument) cannot pass on a constant.
BEZEL_TEST(lone_generic_null_at_bare_type_param_10647,
           null_at_a_bare_type_param_bound_to_a_nullable_class_is_admitted) {
    auto r = runAot(R"BZ(
module P;
public class Animal
  public Name: string;
  public constructor(n: string) Name := n; end constructor;
end Animal;
public static class Q
  public static method F<T>(xs: Array<T>, p: T): T return p; end F;
end Q;
public class Program
  public static method Main()
    var xs: Array<Animal?> := [new Animal("a")];
    var nulls := 0;
    for var i in 0..<200 do
      var p := Q.F(xs, null);
      if p = null then nulls := nulls + 1; end;
    end;
    Console.WriteLine(nulls);
    Console.WriteLine(xs.Count);
    Console.WriteLine(xs[0]?.Name ?? "none");
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("200\n1\na\n"));
    assertNoLeak(r);
}
