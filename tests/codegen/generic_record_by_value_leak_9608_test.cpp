// fix #9608 (§9.1 / §9.7 / §28.3 / §28.9 / §14.1, v0.360): a GENERIC record
// local that BORROWS a named `string` local leaked that string once per
// iteration.
//
// THE SHAPE. `record Box<T>(V: T, K: int)` instantiated at `Box<string>`:
// the synthesized positional constructor stores the argument's reference RAW
// (§9.7: a record has "no disposer" — its fields are bare pointer copies, no
// retain), so the record's `V` field ALIASES the string local's single +1.
// Exactly one side may release it. The NON-generic twin has always released
// it at the STRING LOCAL's own scope end (`collectCtorRecordBorrowEligible`,
// the #5855 D arm: the record BORROWS the local, so the local's release
// discharges the one +1) — but the collector REFUSED every generic record
// (`!rt->genericArgs.empty()` and `!ts->genericParams.empty()`), so for a
// generic instantiation NOBODY released the string: the string walk kept
// reading the construction argument as an ESCAPE (the local's release stayed
// disarmed) and the record was not a "provably fresh construction" either (a
// borrow is not a +1 producer, so the record armed no field release of its
// own). The string leaked once per iteration.
//
// MEASURED (base r30-c1 @ 5a4a0f87b, bezelc --sanitize=address, the issue's
// literal repro, 200 iterations): "SUMMARY: AddressSanitizer: 7253 byte(s)
// leaked in 398 allocation(s)" — byte-identical to the issue's measurement,
// and the non-generic twin does not leak.
//
// The leak is NOT specific to the BY-VALUE pass the issue's repro uses: the
// same generic record leaks with NO call at all, and with a scalar field
// read only. The by-value pass merely made the issue's repro the first
// shape anyone measured. The generic-specific refusal is therefore in the
// ctor-borrow eligibility, which is read at the ERASED DECLARATION; the fix
// reads it at the INSTANTIATION (§14.1).
//
// The IR says the same thing: in the non-generic twin `main` carries the
// scope-end `bz_string_release` of the string local's slot (and the
// exception-path releases of it); in the generic instantiation there is NO
// such release at all.
//
// TESTS (this file). Three rows are RED on the base (LeakSanitizer) and
// GREEN with the fix; the fourth is the named CONTROL — a callee that really
// KEEPS the record — which must stay correct (no use-after-free, no
// over-release) and is red under the plausible wrong fix the commit body
// names (releasing the record's borrowed string while the callee still names
// it).

#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAotChecked;
using bezel::test::runAotCheckedLenient;

namespace {
// The generated-code ASan/LSan oracle: the program must run, exit 0
// (LeakSanitizer turns a leak into a non-zero exit) and print `expected`.
void expectCleanRun(const std::string& program, const std::string& expected) {
    auto r = runAotChecked(program);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
}

// The CONTROL's oracle: LeakSanitizer OFF (the program keeps its string on
// purpose — the callee owns it), but the generated code stays
// AddressSanitizer-instrumented, so a use-after-free / double-free / OOB in
// it is still caught (`ran=false`).
bool didNotCrash(const std::string& program) {
    auto r = runAotCheckedLenient(program);
    return r.ran;
}
}  // namespace

// §9.7 / §28.3 / §28.9: the issue #9608 literal repro — a GENERIC record
// local holding a runtime string, passed BY VALUE to a method that keeps
// nothing. The string is released at the string local's scope end.
BEZEL_TEST(generic_record_by_value_leak_9608,
           issue_repro_generic_record_by_value_releases_string_spec_9_7_s28_9) {
    expectCleanRun(
        "module M; import System; "
        "public record Box<T>(V: T, K: int) "
        "  public method Key(): int => K; "
        "end Box; "
        "public class Program "
        "  private static method Take(o: Box<string>): int => 1; "
        "  public static method Main() "
        "    var i := 0; "
        "    var total := 0; "
        "    while i < 200 do "
        "      var s := \"v\" + i.ToString(); "
        "      var b := new Box<string>(s, 100); "
        "      total := total + Take(b); "
        "      i := i + 1; "
        "    end; "
        "    Console.WriteLine(total); "
        "  end Main; "
        "end Program;",
        "200\n");
}

// §9.7 / §14.1 / §28.9: the same shape over a TWO-PARAMETER generic record —
// the field's declared type (`A`) is resolved through the instantiation's
// type arguments (§14.1), and the SECOND parameter (`B` at `int`) is not a
// string field at all.
BEZEL_TEST(generic_record_by_value_leak_9608,
           two_parameter_generic_pair_by_value_releases_string_spec_9_7_s14_1) {
    expectCleanRun(
        "module M; import System; "
        "public record Pair<A, B>(First: A, Second: B); "
        "public class Program "
        "  private static method Take(o: Pair<string, int>): int => 1; "
        "  public static method Main() "
        "    var i := 0; "
        "    var total := 0; "
        "    while i < 200 do "
        "      var s := \"v\" + i.ToString(); "
        "      var p := new Pair<string, int>(s, 7); "
        "      total := total + Take(p); "
        "      i := i + 1; "
        "    end; "
        "    Console.WriteLine(total); "
        "  end Main; "
        "end Program;",
        "200\n");
}

// §9.7 / §28.9: the generic record's borrow with NO call at all — the
// by-value pass is not what makes the string leak, so the row that pins the
// fix's real subject is here too (the record local is only read through a
// SCALAR field, the one use the strict escape walk admits).
BEZEL_TEST(generic_record_by_value_leak_9608,
           generic_borrow_without_any_call_releases_string_spec_9_7_s28_9) {
    expectCleanRun(
        "module M; import System; "
        "public record Box<T>(V: T, K: int); "
        "public class Program "
        "  public static method Main() "
        "    var i := 0; "
        "    var total := 0; "
        "    while i < 200 do "
        "      var s := \"v\" + i.ToString(); "
        "      var b := new Box<string>(s, 100); "
        "      total := total + b.K; "
        "      i := i + 1; "
        "    end; "
        "    Console.WriteLine(total); "
        "  end Main; "
        "end Program;",
        "20000\n");
}

// §9.7 / §28.9: the CONTROL — a callee that really KEEPS the record (stores
// it in a class field) and reads the kept record's string field AFTER the
// caller's scope. The record's borrowed string must NOT be released while
// the callee still names it: this row is red under the plausible wrong fix
// (releasing the record local's payload at the call site, or admitting the
// borrow for an escaping callee) — the read after the loop would then be a
// use-after-free. Green on the base (the string simply stays alive: the
// callee owns it), and green with the fix.
BEZEL_TEST(generic_record_by_value_leak_9608,
           escaping_callee_keeps_the_borrowed_string_spec_9_7_s28_9) {
    const char* prog =
        "module M; import System; "
        "public record Box<T>(V: T, K: int); "
        "public class Holder "
        "  private _kept: Box<string>; "
        "  public constructor() "
        "    _kept := new Box<string>(\"k\", 0); "
        "  end constructor; "
        "  public method Keep(o: Box<string>): int "
        "    _kept := o; "
        "    return 1; "
        "  end Keep; "
        "  public method HeldLength(): int "
        "    return _kept.V.Length; "
        "  end HeldLength; "
        "end Holder; "
        "public class Program "
        "  public static method Main() "
        "    var h := new Holder(); "
        "    var i := 0; "
        "    var total := 0; "
        "    while i < 200 do "
        "      var s := \"v\" + i.ToString(); "
        "      var b := new Box<string>(s, 100); "
        "      total := total + h.Keep(b); "
        "      i := i + 1; "
        "    end; "
        "    total := total + h.HeldLength(); "
        "    Console.WriteLine(total); "
        "  end Main; "
        "end Program;";
    BEZEL_EXPECT_TRUE(didNotCrash(prog));
    auto r = runAotCheckedLenient(prog);
    // 200 calls + the KEPT record's string length ("v199" -> 4).
    BEZEL_EXPECT_EQ(r.stdoutText, "204\n");
}
