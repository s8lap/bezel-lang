// Regression tests for #9618 — a record LOCAL that BORROWS a named `string`
// local leaked that string once per iteration when the record local was used
// in a MEMBER CALL (`b.Key()`).
//
// THE DEFECT (MEASURED on this fix's parent, r30-c1 @ 52c3cfaa9).
//
// §9.7 (v0.360): a record has no disposer — the synthesized positional
// constructor stores each argument's reference RAW, so `new Box(s, 1)`
// BORROWS the string local `s`, and `s`'s own scope-end release frees the one
// +1 the two share (§28.3 / §28.9). That discharge is armed only when the
// record local is STRICTLY call-bounded (`recordLocalStrictlyCallBounded`,
// the #5855 ctor-borrow path): the strict escape walk
// (`ValueParamEscapeWalker`) read a member CALL on the record local as an
// ESCAPE outright — the callee runs user code with `this` bound to the
// receiver (§9 "Value receivers are borrows"), and that code might copy the
// payload somewhere that outlives the string. So `s`'s release stayed
// disarmed and the string leaked, for the plain record and the generic one
// alike (the issue's 7290 B / 400 allocations).
//
// THE FIX. The strict walk asks the callee-body verdict the record-mode walk
// already asks (`Emitter::isCalleeValueReceiverNonEscaping`, #9492): a member
// call whose callee leaves no unowned alias of the receiver's payload behind
// is a READ. The same rule applies to a by-value RECORD PARAMETER the callee
// member-calls (`isCalleeValueParamNonEscaping`), so a record local passed
// to such a callee is call-bounded too.
//
// ORACLE: `runAotChecked` (ASan over the generated module + LeakSanitizer at
// exit). Every row LOOPS 200 times inside the program and asserts the
// program's own output, so neither a per-iteration leak nor a silent
// zero-fill can pass.
//
// FAIL-WITHOUT / PASS-WITH. Every `expectCleanRun` row is RED on the base;
// the CONTROL (the callee really keeps the record, and the record is read
// AFTER the loop) pins the soundness direction: the borrowed string must not
// be released while a kept copy still names it.
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAotChecked;
using bezel::test::runAotCheckedLenient;

namespace {
void expectCleanRun(const std::string& program, const std::string& expected) {
    auto r = runAotChecked(program);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
}
}  // namespace

// §9.7 / §28.3 / §28.9: the issue's literal repro — a member CALL on a plain
// record local that borrows a named string local.
BEZEL_TEST(record_borrow_member_call_leak_9618,
           issue_repro_member_call_on_borrowing_record_releases_string_spec_9_7) {
    expectCleanRun(
        "module M; import System; "
        "public record Box(V: string, K: int) "
        "  public method Key(): int => K; "
        "end Box; "
        "public class Program "
        "  public static method Main() "
        "    var i := 0; "
        "    var total := 0; "
        "    while i < 200 do "
        "      var s := \"abcdefgh\" + i.ToString(); "
        "      var b := new Box(s, 1); "
        "      total := total + b.Key(); "
        "      i := i + 1; "
        "    end; "
        "    Console.WriteLine(total); "
        "  end Main; "
        "end Program;",
        "200\n");
}

// §9.7 / §14.1 / §28.9: the generic twin — the leak is generic-independent.
BEZEL_TEST(record_borrow_member_call_leak_9618,
           generic_record_member_call_releases_string_spec_9_7_s14_1) {
    expectCleanRun(
        "module M; import System; "
        "public record Box<T>(V: T, K: int) "
        "  public method Key(): int => K; "
        "end Box; "
        "public class Program "
        "  public static method Main() "
        "    var i := 0; "
        "    var total := 0; "
        "    while i < 200 do "
        "      var s := \"abcdefgh\" + i.ToString(); "
        "      var b := new Box<string>(s, 1); "
        "      total := total + b.Key(); "
        "      i := i + 1; "
        "    end; "
        "    Console.WriteLine(total); "
        "  end Main; "
        "end Program;",
        "200\n");
}

// §9.7 / §28.9: a member whose body READS the borrowed string (`V.Length`)
// still leaves no alias behind, and the program reads the data the fix
// handles (the sum of the string lengths).
BEZEL_TEST(record_borrow_member_call_leak_9618,
           member_reading_string_field_length_releases_string_spec_9_7_s28_9) {
    expectCleanRun(
        "module M; import System; "
        "public record Box(V: string, K: int) "
        "  public method VLen(): int => V.Length; "
        "end Box; "
        "public class Program "
        "  public static method Main() "
        "    var i := 0; "
        "    var total := 0; "
        "    while i < 200 do "
        "      var s := \"abcdefgh\" + i.ToString(); "
        "      var b := new Box(s, 1); "
        "      total := total + b.VLen(); "
        "      i := i + 1; "
        "    end; "
        "    Console.WriteLine(total); "
        "  end Main; "
        "end Program;",
        "2090\n");
}

// §9.7 / §28.3 / §28.9: the record passed BY VALUE to a callee whose body
// member-calls its parameter — the parameter spelling of the same rule.
BEZEL_TEST(record_borrow_member_call_leak_9618,
           record_passed_to_callee_that_member_calls_it_releases_string_spec_9_7) {
    expectCleanRun(
        "module M; import System; "
        "public record Box(V: string, K: int) "
        "  public method Key(): int => K; "
        "end Box; "
        "public class Program "
        "  private static method Use(b: Box): int => b.Key(); "
        "  public static method Main() "
        "    var i := 0; "
        "    var total := 0; "
        "    while i < 200 do "
        "      var s := \"abcdefgh\" + i.ToString(); "
        "      var b := new Box(s, 1); "
        "      total := total + Use(b); "
        "      i := i + 1; "
        "    end; "
        "    Console.WriteLine(total); "
        "  end Main; "
        "end Program;",
        "200\n");
}

// §9 "Value receivers are borrows" / §9.7 / §28.9: the CONTROL — a member
// that STORES `this` into a class field keeps a raw copy of the record, so
// the borrowed string must stay alive while the kept copy names it. The
// kept record's string is read AFTER the loop: a release at the string
// local's scope end would make that read a use-after-free. Green on the base
// (the string leaks instead) and green with the fix; red under the plausible
// wrong fix that treats EVERY member call as call-bounded.
BEZEL_TEST(record_borrow_member_call_leak_9618,
           member_that_stores_this_keeps_the_borrowed_string_spec_9_s9_7) {
    const char* prog =
        "module M; import System; "
        "public class Holder "
        "  public Kept: Box? := null; "
        "end Holder; "
        "public record Box(V: string, K: int) "
        "  public method Stash(h: Holder): int "
        "    h.Kept := this; "
        "    return K; "
        "  end Stash; "
        "end Box; "
        "public class Program "
        "  public static method Main() "
        "    using var h := new Holder(); "
        "    var i := 0; "
        "    var total := 0; "
        "    while i < 200 do "
        "      var s := \"abcdefgh\" + i.ToString(); "
        "      var b := new Box(s, 1); "
        "      total := total + b.Stash(h); "
        "      i := i + 1; "
        "    end; "
        "    var k := h.Kept!; "
        "    total := total + k.V.Length; "
        "    Console.WriteLine(total); "
        "  end Main; "
        "end Program;";
    auto r = runAotCheckedLenient(prog);
    BEZEL_EXPECT_TRUE(r.ran);
    // 200 calls + the KEPT record's string ("abcdefgh199" -> 11).
    BEZEL_EXPECT_EQ(r.stdoutText, "211\n");
}
