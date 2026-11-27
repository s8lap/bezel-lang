// Regression tests for #9682 — a record LOCAL that BORROWS a named `string`
// local still leaked that string once per iteration through three uses of
// the record local that #9618 left as outright escapes of the strict escape
// walk (`ValueParamEscapeWalker`, via `recordLocalStrictlyCallBounded`):
//
//   1. a COMPUTED PROPERTY read (`b.Dbl`),
//   2. a member that RETURNS ITS STRING FIELD (`Get(): string => V`),
//   3. a member that calls a SIBLING member by its bare name
//      (`Twice(): int => K + VLen()`).
//
// THE DEFECT (MEASURED on this fix's parent, r30-c1 @ 782412315).
//
// §9.7 (v0.360): a record has no disposer — the synthesized positional
// constructor stores each argument's reference RAW, so `new Box(s, 1)`
// BORROWS the string local `s`, and `s`'s own scope-end release frees the one
// +1 the two share (§28.3 / §28.9). That discharge is armed only when the
// record local is STRICTLY call-bounded; #9618 made a member CALL a read when
// the callee is receiver-non-escaping (`Emitter::isCalleeValueReceiverNonEscaping`,
// #9492), but the three shapes above each still answered "escape":
//   * the walk's MemberAccessExpr arm read every non-storage member as an
//     escape, so a getter (user code over the receiver, like a method) was
//     never asked;
//   * the receiver walk read a returned string-field read as an escape,
//     although a returned string carries its own reference (#429 / #1747);
//   * the receiver walk read a bare call of a sibling member as an escape
//     (the #9492 fix-forward 2 conservatism), although the sibling is itself
//     receiver-non-escaping.
//
// THE FIX. One receiver verdict for all of them: a getter is walked by the
// method-body walk; a non-null `string` result makes a returned string-field
// read a read; a bare sibling call is a read iff the sibling's own verdict is
// "non-escaping" (recursive; a cycle reads the in-progress seed = "escapes").
//
// ORACLE: `runAotChecked` (ASan over the generated module + LeakSanitizer at
// exit). Every row LOOPS 200 times inside the program and asserts the
// program's own output, so neither a per-iteration leak nor a silent
// zero-fill can pass.
//
// FAIL-WITHOUT / PASS-WITH. Every `expectCleanRun` row is RED on the base.
// The two CONTROLS (a getter / a sibling that really keeps the record, read
// AFTER the loop) pin the soundness direction: the borrowed string must not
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

// §9 "Value receivers are borrows" / §9.7 / §28.9: the issue's literal repro 1
// — a COMPUTED PROPERTY read on a plain record local that borrows a named
// string local.
BEZEL_TEST(record_borrow_member_forms_leak_9682,
           computed_property_read_on_borrowing_record_releases_string_spec_9_7) {
    expectCleanRun(
        "module M; import System; "
        "public record Box(V: string, K: int) "
        "  public property Dbl: int => K * 2; "
        "end Box; "
        "public class Program "
        "  public static method Main() "
        "    var i := 0; "
        "    var total := 0; "
        "    while i < 200 do "
        "      var s := \"abcdefgh\" + i.ToString(); "
        "      var b := new Box(s, 1); "
        "      total := total + b.Dbl; "
        "      i := i + 1; "
        "    end; "
        "    Console.WriteLine(total); "
        "  end Main; "
        "end Program;",
        "400\n");
}

// §9 / §9.7 / §28.9: a getter that READS the borrowed string (`V.Length`),
// with a BLOCK body — the program reads the data the fix handles (the sum of
// the string lengths plus K).
BEZEL_TEST(record_borrow_member_forms_leak_9682,
           block_getter_reading_string_length_releases_string_spec_9_7_s28_9) {
    expectCleanRun(
        "module M; import System; "
        "public record Box(V: string, K: int) "
        "  public property Weight: int "
        "    get => do "
        "      var n := V.Length; "
        "      return n + K; "
        "    end; "
        "  end Weight; "
        "end Box; "
        "public class Program "
        "  public static method Main() "
        "    var i := 0; "
        "    var total := 0; "
        "    while i < 200 do "
        "      var s := \"abcdefgh\" + i.ToString(); "
        "      var b := new Box(s, 1); "
        "      total := total + b.Weight; "
        "      i := i + 1; "
        "    end; "
        "    Console.WriteLine(total); "
        "  end Main; "
        "end Program;",
        "2290\n");
}

// §9 / §9.7 / §28.3 / §28.9 / #429 / #1747: the issue's repro 2 — a member
// that RETURNS its string field. The returned string carries its own
// reference, so the caller's `g` and the borrowed `s` are released once each.
BEZEL_TEST(record_borrow_member_forms_leak_9682,
           member_returning_string_field_releases_string_spec_9_7_s28_3) {
    expectCleanRun(
        "module M; import System; "
        "public record Box(V: string, K: int) "
        "  public method Get(): string => V; "
        "end Box; "
        "public class Program "
        "  public static method Main() "
        "    var i := 0; "
        "    var total := 0; "
        "    while i < 200 do "
        "      var s := \"abcdefgh\" + i.ToString(); "
        "      var b := new Box(s, 1); "
        "      var g := b.Get(); "
        "      total := total + g.Length; "
        "      i := i + 1; "
        "    end; "
        "    Console.WriteLine(total); "
        "  end Main; "
        "end Program;",
        "2090\n");
}

// §9 / §9.7 / §28.9: the issue's repro 3 — a member that calls a SIBLING
// member by its bare name, on a GENERIC record (the leak is generic-
// independent), and the sibling reads the borrowed string.
BEZEL_TEST(record_borrow_member_forms_leak_9682,
           generic_record_member_calling_sibling_releases_string_spec_9_7_s14_1) {
    expectCleanRun(
        "module M; import System; "
        "public record Box<T>(V: T, K: int) "
        "  public method Key(): int => K; "
        "  public method Twice(): int => K + Key(); "
        "end Box; "
        "public class Program "
        "  public static method Main() "
        "    var i := 0; "
        "    var total := 0; "
        "    while i < 200 do "
        "      var s := \"abcdefgh\" + i.ToString(); "
        "      var b := new Box<string>(s, 1); "
        "      total := total + b.Twice(); "
        "      i := i + 1; "
        "    end; "
        "    Console.WriteLine(total); "
        "  end Main; "
        "end Program;",
        "400\n");
}

// §9 / §9.7 / §28.9: the issue's repro 3 verbatim, on a plain record whose
// sibling reads the borrowed string, called together with the sibling itself.
BEZEL_TEST(record_borrow_member_forms_leak_9682,
           member_calling_sibling_that_reads_string_releases_string_spec_9_7_s28_9) {
    expectCleanRun(
        "module M; import System; "
        "public record Box(V: string, K: int) "
        "  public method VLen(): int => V.Length; "
        "  public method Twice(): int => K + VLen(); "
        "end Box; "
        "public class Program "
        "  public static method Main() "
        "    var i := 0; "
        "    var total := 0; "
        "    while i < 200 do "
        "      var s := \"abcdefgh\" + i.ToString(); "
        "      var b := new Box(s, 1); "
        "      total := total + b.VLen() + b.Twice(); "
        "      i := i + 1; "
        "    end; "
        "    Console.WriteLine(total); "
        "  end Main; "
        "end Program;",
        "4380\n");
}

// §9 "Value receivers are borrows" / §9.7 / §28.9: the CONTROL for the
// sibling arm — a bare SIBLING that STORES `this` keeps a raw copy of the
// record, so the borrowed string must stay alive while the kept copy names
// it. The kept record's string is read AFTER the loop: a release at the
// string local's scope end would make that read a use-after-free. Green on
// the base (the string leaks instead) and with the fix; red under the
// plausible wrong fix that admits EVERY bare sibling call.
BEZEL_TEST(record_borrow_member_forms_leak_9682,
           sibling_that_stores_this_keeps_the_borrowed_string_spec_9_s9_7) {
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
        "  public method Twice(h: Holder): int => K + Stash(h); "
        "end Box; "
        "public class Program "
        "  public static method Main() "
        "    using var h := new Holder(); "
        "    var i := 0; "
        "    var total := 0; "
        "    while i < 200 do "
        "      var s := \"abcdefgh\" + i.ToString(); "
        "      var b := new Box(s, 1); "
        "      total := total + b.Twice(h); "
        "      i := i + 1; "
        "    end; "
        "    var k := h.Kept!; "
        "    total := total + k.V.Length; "
        "    Console.WriteLine(total); "
        "  end Main; "
        "end Program;";
    auto r = runAotCheckedLenient(prog);
    BEZEL_EXPECT_TRUE(r.ran);
    // 200 * (1 + 1) + the KEPT record's string ("abcdefgh199" -> 11).
    BEZEL_EXPECT_EQ(r.stdoutText, "411\n");
}

// §9 "Value receivers are borrows" / §9.7 / §28.9: the CONTROL for the getter
// arm — a computed property whose getter STORES `this` into a class field
// keeps a raw copy of the record. Green on the base and with the fix; red
// under the plausible wrong fix that admits EVERY computed-property read.
BEZEL_TEST(record_borrow_member_forms_leak_9682,
           getter_that_stores_this_keeps_the_borrowed_string_spec_9_s9_7) {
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
        "  public property Same: Box => this; "
        "end Box; "
        "public class Program "
        "  public static method Main() "
        "    using var h := new Holder(); "
        "    var i := 0; "
        "    var total := 0; "
        "    while i < 200 do "
        "      var s := \"abcdefgh\" + i.ToString(); "
        "      var b := new Box(s, 1); "
        "      var c := b.Same; "
        "      h.Kept := c; "
        "      total := total + 1; "
        "      i := i + 1; "
        "    end; "
        "    var k := h.Kept!; "
        "    total := total + k.V.Length; "
        "    Console.WriteLine(total); "
        "  end Main; "
        "end Program;";
    auto r = runAotCheckedLenient(prog);
    BEZEL_EXPECT_TRUE(r.ran);
    // 200 + the KEPT record's string ("abcdefgh199" -> 11).
    BEZEL_EXPECT_EQ(r.stdoutText, "211\n");
}
