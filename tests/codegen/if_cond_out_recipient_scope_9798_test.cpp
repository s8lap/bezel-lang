// Spec-derived regression tests for issue #9798: an inline `out` recipient
// introduced by an `if` / `elif` CONDITION was disposed at the END OF THE `if`
// STATEMENT instead of at the end of the enclosing block.
//
// §22.4 (v0.360): "The variable's scope is the enclosing block, from the call
// onward. It is in scope in both branches of any surrounding `if` and after
// the call." The same section's `out using var` example:
//
//     if factory.TryCreate(config, out using var conn) then
//       // conn is owned and non-null here; disposed at end of enclosing block
//     end;
//
// Against `OwningStack.TryPop(out owned item: T?)` (stdlib §4.11) an inline
// `out var b` is an owned local under the standard owned-local discharge
// rules (§22.4, §28.3), so an undischarged `b` is auto-dropped at the end of
// its scope (the enclosing block). Codegen pushed a dedicated condition scope
// in `lowerIf` and drained it at the `if.end` merge, so the popped element was
// destroyed at the `if`'s end and a read after the `if` saw `null`: `b!.v`
// threw NullReferenceException, and `b <> null` took the wrong branch.
//
// Every row was MEASURED red on r30-c1 (d345d44d8): the runAot rows print
// "dtor 7" before the read and then fail the read (wrong stdout and a
// non-zero exit); the ASan rows (200 iterations, the value read after the
// `if` summed into the exit code) fail with the NullReferenceException.
//
// per §22.4, §28.3 (v0.360); stdlib §4.11

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/run_under_asan.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// A class whose destructor prints, so stdout shows WHEN the element dies.
std::string program(const std::string& body) {
    return std::string(
               "module M; import System;\n"
               "class Pt\n"
               "  public v: int;\n"
               "  public constructor(v: int) this.v := v; end constructor;\n"
               "  destructor Console.WriteLine(\"dtor \" + this.v.ToString());"
               " end destructor;\n"
               "end Pt;\n"
               "public class Program\n"
               "  public static method Main(): int\n"
               "    var sum := 0;\n"
               "    using var st := new OwningStack<Pt>();\n"
               "    st.Push(new Pt(7));\n") +
           body +
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

void expectStdout(const JitResult& r, const char* want) {
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string(want));
}

// 200 iterations; the value read AFTER the `if` is summed, so the program
// returns 0 only if every read saw its own element (0 + 1 + ... + 199).
std::string popLoop(const std::string& guardAndRead) {
    return std::string(
               "module M; import System;\n"
               "class Pt\n"
               "  public v: int;\n"
               "  public constructor(v: int) this.v := v; end constructor;\n"
               "end Pt;\n"
               "public class Program\n"
               "  public static method Main(): int\n"
               "    var sum := 0;\n"
               "    using var st := new OwningStack<Pt>();\n"
               "    var i := 0;\n"
               "    while i < 200 do\n"
               "      st.Push(new Pt(i));\n") +
           guardAndRead +
           "      i += 1;\n"
           "    end;\n"
           "    if sum = 19900 then return 0; end;\n"
           "    return 2;\n"
           "  end Main;\n"
           "end Program;\n";
}

}  // namespace

// ROW 1 — the issue's repro: `if st.TryPop(out var b) then … else return 1;
// end;` and a read of `b` after the `if`. The element lives to the end of
// Main (the enclosing block), so its destructor runs after the read.
BEZEL_TEST(if_cond_out_recipient_scope_9798,
           trypop_then_else_return_read_after_if_spec_22_4) {
    expectStdout(
        runAot(program(
            "    if st.TryPop(out var b) then Console.WriteLine(\"then\");"
            " else return 1; end;\n"
            "    Console.WriteLine(\"after-if\");\n"
            "    Console.WriteLine(b!.v);\n")),
        "then\nafter-if\n7\ndtor 7\n");
}

// ROW 2 — no `else`: the recipient is nullable, so the read after the `if`
// is legal on both paths (§22.4 "Scope is not definite assignment").
BEZEL_TEST(if_cond_out_recipient_scope_9798,
           trypop_then_only_null_test_after_if_spec_22_4) {
    expectStdout(
        runAot(program(
            "    if st.TryPop(out var b) then sum += 1; end;\n"
            "    if b = null then Console.WriteLine(\"b is null\");"
            " else Console.WriteLine(b.v); end;\n")),
        "7\ndtor 7\n");
}

// ROW 3 — the spec's own `out using var` example: "disposed at end of
// enclosing block", not at the end of the `if`.
BEZEL_TEST(if_cond_out_recipient_scope_9798,
           out_using_var_disposed_at_enclosing_block_end_spec_22_4) {
    expectStdout(
        runAot(program(
            "    if st.TryPop(out using var b) then Console.WriteLine(\"then\");"
            " end;\n"
            "    Console.WriteLine(\"after-if\");\n"
            "    if b <> null then Console.WriteLine(b.v); end;\n")),
        "then\nafter-if\n7\ndtor 7\n");
}

// ROW 4 — an `elif` condition introduces the recipient.
BEZEL_TEST(if_cond_out_recipient_scope_9798,
           elif_condition_recipient_read_after_if_spec_22_4) {
    expectStdout(
        runAot(program(
            "    if sum > 5 then return 3;"
            " elif st.TryPop(out var b) then Console.WriteLine(\"elif\");"
            " else return 1; end;\n"
            "    Console.WriteLine(b!.v);\n")),
        "elif\n7\ndtor 7\n");
}

// ROW 5 — the leak/use-after-free leg of ROW 1 under ASan + LSan, in a loop:
// every iteration reads its own element after the `if` and the element is
// given back exactly once at the end of the loop body.
BEZEL_TEST(if_cond_out_recipient_scope_9798,
           trypop_read_after_if_in_loop_asan_clean_spec_22_4_28_3) {
    BEZEL_EXPECT_EQ(
        bezel::test::runUnderAsanValue(
            popLoop("      if st.TryPop(out var b) then sum += 0;"
                    " else return 1; end;\n"
                    "      sum += b!.v;\n"),
            0, "bezel_9798_trypop_loop"),
        0);
}

// ROW 6 — the `out using var` leg of ROW 3 under ASan + LSan, in a loop.
BEZEL_TEST(if_cond_out_recipient_scope_9798,
           out_using_var_read_after_if_in_loop_asan_clean_spec_22_4_28_3) {
    BEZEL_EXPECT_EQ(
        bezel::test::runUnderAsanValue(
            popLoop("      if st.TryPop(out using var b) then sum += 0; end;\n"
                    "      if b <> null then sum += b.v; end;\n"),
            0, "bezel_9798_out_using_loop"),
        0);
}

// ROW 7 — a PRE-DECLARED recipient passed as plain `out b` against
// `out owned` "adopts owned on every normal-return path of the call" (§22.4);
// the adopted value lives to the end of the block `b` was declared in.
BEZEL_TEST(if_cond_out_recipient_scope_9798,
           predeclared_trypop_read_after_if_spec_22_4) {
    expectStdout(
        runAot(program(
            "    var b: Pt? := null;\n"
            "    if st.TryPop(out b) then Console.WriteLine(\"then\");"
            " else return 1; end;\n"
            "    Console.WriteLine(b!.v);\n")),
        "then\n7\ndtor 7\n");
}

// ROW 8 — a lambda in the `then` branch captures the recipient (§27.5); the
// capture lives as long as the recipient's own scope, so the read after the
// `if` still sees the element (on the base the capture's release ran at the
// `if`'s end and the read was a heap-use-after-free).
BEZEL_TEST(if_cond_out_recipient_scope_9798,
           captured_in_then_read_after_if_spec_22_4_27_5) {
    expectStdout(
        runAot(program(
            "    if st.TryPop(out var b) then\n"
            "      var f := lambda() => b!.v;\n"
            "      Console.WriteLine(f());\n"
            "    end;\n"
            "    Console.WriteLine(\"after-if\");\n"
            "    if b <> null then Console.WriteLine(b.v); end;\n")),
        "7\nafter-if\n7\ndtor 7\n");
}
