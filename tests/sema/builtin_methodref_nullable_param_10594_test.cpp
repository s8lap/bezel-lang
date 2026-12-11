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
//
// THE FIX-FORWARD ROWS (#10594, rev-m122's rejection). The `string`-slot
// relation the fix adds is a relation between two MODIFIER-LESS slots:
// §27.1.1's parameter bullet makes a `ref`/`out`/`out owned` slot INVARIANT
// "whatever its type" — "a `(ref Animal) -> ()` value is not usable where
// `(ref Dog) -> ()` is expected ..., nor an `(out string?) -> ()` value where
// `(out string) -> ()` is" — so the helper's `string`/`string?` branch must
// not reach a modifier slot. Rows 5 and 6 are that rule's TWO named cases
// (the `out` slot and the `ref` slot), REJECT rows: they are RED on the
// fix-forward-LESS tip (the branch reached the modifier slot, the programs
// compiled, and the admitted ones stored a `null` into the caller's
// non-nullable `string` and then SEGFAULTED on `x.Length`). Rows 7 and 8 are
// the relation's OWN admitted cases — the lambda twin and the return-slot
// twin — so a wrong fix that over-narrows (deleting the `string` relation
// altogether, say) is caught too.
#include <string>

#include "support/aot_result_asserts.hpp"  // failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"          // runAot
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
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

// ── THE FIX-FORWARD ROWS: §27.1.1's `ref`/`out` SLOT INVARIANCE ────────────

// The `out` slot case, VERBATIM from §27.1.1's parameter bullet ("nor an
// `(out string?) -> ()` value where `(out string) -> ()` is"). The value
// `g` is a `(out string?) -> ()` — its callee writes a `null` through the
// caller's location — and the target `h` promises a non-nullable `string`.
// A `ref`/`out` slot is INVARIANT "whatever its type", so the assignment is a
// COMPILE ERROR.
//
// The program is the reviewer's probe (rev-m122's `s1_out_null_launder.bzl`)
// VERBATIM, run part included: on the fix-forward-LESS tip it COMPILED, the
// callee stored the `null` into the caller's non-nullable `string`, and the
// program then SEGFAULTED on `x.Length` — so this row must see a REJECT, not
// a crash.
const char kOutSlotInvariant[] = R"bzl(module P;
public class Program
  public static method F(out s: string?)
    s := null;
  end F;
  public static method Main(): int
    var g: (out string?) -> () := F;
    var h: (out string) -> () := g;
    var x: string := "init";
    h(out x);
    Console.WriteLine($"{x.Length}");
    return 0;
  end Main;
end Program;
)bzl";

// The `ref` slot case — the same rule, the other modifier: a `ref` slot is
// invariant too ("A `ref`, `out` or `out owned` slot is invariant, whatever
// its type"), so a `(ref string?) -> ()` value is not usable where a
// `(ref string) -> ()` is expected. The reviewer's probe
// (`s2_ref_null_launder.bzl`) VERBATIM.
const char kRefSlotInvariant[] = R"bzl(module P;
public class Program
  public static method F(ref s: string?)
    s := null;
  end F;
  public static method Main(): int
    var g: (ref string?) -> () := F;
    var h: (ref string) -> () := g;
    var x: string := "init";
    h(ref x);
    Console.WriteLine($"{x.Length}");
    return 0;
  end Main;
end Program;
)bzl";

// The relation's OWN admitted case, parameter side: a `(string?) -> bool`
// value is usable where a `(string) -> bool` is expected (§27.1.1's
// parameter bullet: "a `(string?) -> ()` value [is usable] where `(string) ->
// ()` is"). The LAMBDA spelling is §27.3's "Admission at a target-typed
// non-call position" — the lambda's written parameter `string?` is judged
// "as a value's parameter slot under §27.1.1". `Take` calls the predicate
// with `"x"`, so the first lambda (`s = null`) answers `false` and the
// second (`s <> null`) answers `true` — 0 and 1.
//
// The loop runs the pair 200 times: the row is also the LEAK check for the
// relation (a formed function value must not leak over its lifetime).
const char kLambdaStringParamTwin[] = R"bzl(module P;
public class Helper
  public static method Take(f: (string) -> bool): int
    if f("x") then return 1; end if;
    return 0;
  end Take;
end Helper;
public class Program
  public static method Main(): int
    for var i in 0..<200 do
      Console.WriteLine($"{Helper.Take(lambda(s: string?) => s = null)}");
      Console.WriteLine($"{Helper.Take(lambda(s: string?) => s <> null)}");
    end for;
    return 0;
  end Main;
end Program;
)bzl";

// The relation's OWN admitted case, return side: §27.1.1's return bullet —
// "a `() -> string` value [is usable] as `() -> string?`" (the covariant
// direction: the value's `string` reaches the target's `string?` by the
// nullable lift), while the reverse is not. The formed value `g` keeps its
// own `() -> string` type; the target `h` is a view of it. The loop runs it
// 200 times (the row is also the leak check).
const char kReturnStringToNullable[] = R"bzl(module P;
public class Program
  public static method Get(): string
    return "hello";
  end Get;
  public static method Main(): int
    for var i in 0..<200 do
      var g: () -> string := Get;
      var h: () -> string? := g;
      var r := h();
      if r <> null then Console.WriteLine(r); end if;
    end for;
    return 0;
  end Main;
end Program;
)bzl";

// The harness packs the driver's whole stderr into ONE Diagnostic; a leak or
// sanitizer report arrives in its message text.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// A value row: the program must compile, run, print exactly `out`, exit 0,
// and leak nothing (the ASan/LSan leg of this suite reads the report here).
void expectStdout(const char* program, const std::string& out) {
    auto r = runAot(program);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

// A reject row: the program must fail at COMPILE time, with a real source
// location, and the diagnostic must name the conversion it refused. The
// needle is the §5.1 wording the assignment path reports — the same wording
// the base compiler gives for these programs.
void expectRejected(const char* program, const char* needle) {
    auto r = runAot(program);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, needle));
    BEZEL_EXPECT_FALSE(r.ran);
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

// ── §27.1.1's `ref`/`out` SLOT INVARIANCE (the fix-forward's rows) ──────────

// ROW 5 — the `out` slot. §27.1.1's parameter bullet (v0.361): "A `ref`,
// `out` or `out owned` slot is invariant, whatever its type: the callee
// reads and writes the caller's location through it, so its type matches
// exactly, as a `ref` or `out` argument's referent type does (§22.3) — ...
// nor an `(out string?) -> ()` value where `(out string) -> ()` is". The
// `string`-slot relation the #10594 fix adds is a relation between two
// MODIFIER-LESS slots, so it does not reach this one: the assignment is a
// compile error.
//
// RED on the fix-forward-less tip: the branch reached the `out` slot, the
// program compiled, the callee stored the `null` into the caller's
// non-nullable `string`, and the program SEGFAULTED on `x.Length`.
BEZEL_TEST(sema_builtin_methodref_nullable_param_10594,
           out_string_slot_is_invariant) {
    // per §27.1.1 (v0.361) + §22.3 + §7.1
    expectRejected(kOutSlotInvariant,
                   "not implicitly convertible to the target type");
}

// ROW 6 — the `ref` slot, the same rule and the other modifier: a
// `(ref string?) -> ()` value is not usable where a `(ref string) -> ()` is
// expected. RED on the fix-forward-less tip in the same way (the program
// compiled and then SEGFAULTED on `x.Length`).
BEZEL_TEST(sema_builtin_methodref_nullable_param_10594,
           ref_string_slot_is_invariant) {
    // per §27.1.1 (v0.361) + §22.3 + §7.1
    expectRejected(kRefSlotInvariant,
                   "not implicitly convertible to the target type");
}

// ROW 7 — the relation's own admitted case, PARAMETER side: a
// `(string?) -> bool` value is usable where a `(string) -> bool` is expected
// (§27.1.1's parameter bullet: "a `(string?) -> ()` value [is usable] where
// `(string) -> ()` is"), and the LAMBDA spelling of it is judged "as a
// value's parameter slot under §27.1.1" (§27.3). The row is also the leak
// check: the pair runs 200 times.
BEZEL_TEST(sema_builtin_methodref_nullable_param_10594,
           lambda_string_param_is_usable_at_a_nonnullable_string_slot) {
    // per §27.1.1 (v0.361) + §27.3 (v0.360)
    std::string expected;
    for (int i = 0; i < 200; ++i) expected += "0\n1\n";
    expectStdout(kLambdaStringParamTwin, expected);
}

// ROW 8 — the relation's own admitted case, RETURN side: a `() -> string`
// value is usable as a `() -> string?` (§27.1.1's return bullet: "a `() ->
// string` value [is usable] as `() -> string?`", the covariant direction);
// the reverse is not. The row is also the leak check: the pair runs 200
// times.
BEZEL_TEST(sema_builtin_methodref_nullable_param_10594,
           return_string_slot_is_usable_at_a_nullable_string_return) {
    // per §27.1.1 (v0.361)
    std::string expected;
    for (int i = 0; i < 200; ++i) expected += "hello\n";
    expectStdout(kReturnStringToNullable, expected);
}
