// Spec-derived regression test for issue #10594 — the FORMED type of a method
// reference to a built-in static whose parameter is DECLARED `string?`
// (`string.IsNullOrWhiteSpace`, stdlib §9.6) DROPPED the nullability, so the
// reference was REFUSED at a `(string?) -> bool` formal.
//
// THE RULE. §27.6 *Method references* (v0.360) says, of a reference's type:
// "A reference's **formed type** is the callee's own signature read as a
// function type" — the receiver slot removed for a bound reference and leading
// for a type-qualified extension reference, a property's getter as `() -> P` or
// `(Receiver) -> P`. And stdlib §9.6 declares the member as
//
//   public static pure method IsNullOrWhiteSpace(value: string?): bool;
//
// — the parameter is `string?`, and the member is TOTAL over it ("The member is
// total over `string?` — the nullable parameter admits the null and the member
// answers it, so no narrowing is needed at the call").
//
// THE DEFECT. The formed type was `(string) -> bool` — the declared
// nullability was DROPPED — and §27.1.1 *Function-type assignability* (v0.360)
// judges a formed value's parameter slot CONTRAVARIANTLY ("the target's
// parameter type must reach the value's"), so a `(string) -> bool` value cannot
// accept a `string?`: the reference was refused at a `(string?) -> bool` formal
// with "the argument `f` to call to `Take` has a type that is not implicitly
// convertible to the target type (§5.1)", while the LAMBDA spelling of the very
// same predicate — `lambda(s: string?) => true` — was admitted.
//
// THE COMPANION RULE. §27.1.1's parameter bullet gives a `string` slot its OWN
// relation: "a `string` slot relates by the nullable view alone — a `(Animal) ->
// ()` value is usable where `(Dog) -> ()` is, and a `(string?) -> ()` value
// where `(string) -> ()` is, while a `(string) -> ()` value is not usable where
// `(string?) -> ()` is expected (a call through the target would hand a `null`
// to the non-nullable parameter, §7.1)". The compiler did not implement that
// relation — it froze a `string` slot's nullability, the #9108 root-class gap
// repeated for the `String` head — so the corrected formed type alone would
// have REFUSED the reference at the non-nullable `(string) -> bool` formal the
// issue measures as compiling. The relation lands in
// `ExprTC::functionSlotConvertible` (src/sema/ExprTypecheck.cpp), beside the
// #9108 one, and it is the rule §27.3's "Admission at a target-typed non-call
// position" reads for a lambda's written parameter annotation too.
//
// THE ROWS. Rows 1 and 2 are RED on the base compiler (the base refuses to
// compile them at all); rows 3 and 4 are the suite's TWO named boundary
// controls — GREEN on the base, and RED under a plausible wrong fix that
// (a) formed the reference with the nullability dropped but left the §27.1.1
// `string`-slot rule unimplemented (row 3 would then be refused at the
// non-nullable formal) or (b) widened the relation past the spec's own rule
// (row 4's `int.Parse` reference, whose slot is a plain `string`, would then
// be admitted at a `string?` slot or refused at its own).
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The issue's repro, VERBATIM (issue #10594's "MEASURED" program): the
// reference at a `(string?) -> bool` formal. `Take` calls the predicate with
// `"x"` — a NON-null string — so the answer is `false` and `Take` returns `0`.
const char kIssueRepro[] = R"bzl(module P;
public class Helper
  public static method Take(f: (string?) -> bool): int
    if f("x") then return 1; end if;
    return 0;
  end Take;
end Helper;
public class Program
  public static method Main(): int
    Console.WriteLine($"{Helper.Take(string.IsNullOrWhiteSpace)}");
    return 0;
  end Main;
end Program;
)bzl";

// The reference's OWN formed type, read off the local it is bound to: §27.6
// says the formed type is "the callee's own signature read as a function
// type", and this callee's own signature declares `value: string?` — so the
// local's type is `(string?) -> bool` and the reference ACCEPTS a `null`.
// §9.6: the member "is total over `string?` … the nullable parameter admits
// the null and the member answers it", so the answer is `true`.
const char kFormedType[] = R"bzl(module P;
public class Program
  public static method Main(): int
    var f := string.IsNullOrWhiteSpace;
    Console.WriteLine($"{f(null)}");
    return 0;
  end Main;
end Program;
)bzl";

// BOUNDARY CONTROL 1 — the NON-nullable `(string) -> bool` formal, which the
// issue measures as compiling on the base. §27.1.1's `string`-slot rule keeps
// it admitted: the formed `(string?) -> bool` is usable where a `(string) ->
// bool` is expected (the target's `string` reaches the value's `string?` by
// the nullable lift). `f("x")` is `false` — `"x"` is neither null nor
// whitespace — so `TakeNonNull` returns `0`.
const char kNonNullFormal[] = R"bzl(module P;
public class Helper
  public static method TakeNonNull(f: (string) -> bool): int
    if f("x") then return 1; end if;
    return 0;
  end TakeNonNull;
end Helper;
public class Program
  public static method Main(): int
    Console.WriteLine($"{Helper.TakeNonNull(string.IsNullOrWhiteSpace)}");
    return 0;
  end Main;
end Program;
)bzl";

// BOUNDARY CONTROL 2 — another built-in method reference, whose slot is a
// plain `string` and must keep forming exactly as before: `int.Parse` is
// `(string) -> int` (§27.6: "its parameter and return types unify with the
// target's"), and the control READS its argument — the value `41` must come
// back out of the reference, so a row that cannot see a misread argument
// cannot pass here.
const char kIntParse[] = R"bzl(module P;
public class Helper
  public static method Take(f: (string) -> int): int
    return f("41");
  end Take;
end Helper;
public class Program
  public static method Main(): int
    Console.WriteLine($"{Helper.Take(int.Parse)}");
    return 0;
  end Main;
end Program;
)bzl";

// A value row: the program must compile, run, and print exactly `out`.
void expectStdout(const char* program, const std::string& out) {
    auto r = runAot(program);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

}  // namespace

// ── #10594: the formed type of the reference ───────────────────────────────

// THE ISSUE'S REPRO. `string.IsNullOrWhiteSpace` declares `value: string?`
// (stdlib §9.6), so its formed type is `(string?) -> bool` (§27.6) and the
// reference is usable at a `(string?) -> bool` formal. On the base compiler
// this program did not COMPILE: the formed type was `(string) -> bool`, and
// §27.1.1's contravariant parameter rule refused it with "the argument `f` to
// call to `Take` has a type that is not implicitly convertible to the target
// type (§5.1)".
BEZEL_TEST(sema_builtin_methodref_nullable_param_10594,
           reference_is_usable_at_a_nullable_string_formal) {
    // per §27.6 (v0.360) + §27.1.1 (v0.360) + stdlib §9.6 (v0.355)
    expectStdout(kIssueRepro, "0\n");
}

// The same member, read off the reference's OWN formed type: §27.6 forms the
// type from the callee's own signature, so the local's type is `(string?) ->
// bool` and the reference answers a `null` — the member is TOTAL over
// `string?` (stdlib §9.6). On the base compiler this program did not COMPILE
// either: the local's type was `(string) -> bool`, and a `null` argument for a
// non-nullable parameter is refused (§7.1).
BEZEL_TEST(sema_builtin_methodref_nullable_param_10594,
           reference_forms_a_nullable_parameter_slot) {
    // per §27.6 (v0.360) + stdlib §9.6 (v0.355) + §7.1 (v0.360)
    expectStdout(kFormedType, "True\n");
}

// ── BOUNDARY CONTROLS ───────────────────────────────────────────────────────

// CONTROL 1 — the non-nullable `(string) -> bool` formal. GREEN on the base
// (the base formed `(string) -> bool`, which matched the formal exactly) and
// RED under the plausible wrong fix that corrects the formed type but leaves
// §27.1.1's `string`-slot relation unimplemented: the corrected `(string?) ->
// bool` would then be refused where a `(string) -> bool` is expected.
BEZEL_TEST(sema_builtin_methodref_nullable_param_10594,
           reference_is_still_usable_at_a_nonnullable_string_formal) {
    // per §27.1.1 (v0.360) + stdlib §9.6 (v0.355)
    expectStdout(kNonNullFormal, "0\n");
}

// CONTROL 2 — another built-in method reference, unaffected by the fix.
BEZEL_TEST(sema_builtin_methodref_nullable_param_10594,
           int_parse_reference_is_unaffected) {
    // per §27.6 (v0.360) + stdlib §9.2 (v0.355)
    expectStdout(kIntParse, "41\n");
}
