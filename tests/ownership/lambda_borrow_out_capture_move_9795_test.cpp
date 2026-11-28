// Spec-derived regression tests for issue #9795: a lambda that writes a
// captured local through a builtin borrow `out` argument did not carry the
// borrow mark back to the enclosing method.
//
// #9734 tracks the recipient of a builtin borrow `out` (stdlib §4.9
// `OwningDictionary.TryGetValue(key: K, out value: V?)  // out is borrow`,
// §4.11 `OwningStack.TryPeek(out item: T?)  // out is borrow`) as a borrow, so
// `move` of it is rejected (§28.3.7: `var c := move b; // error: b is a
// borrow; there is nothing to transfer`, §28.8). §27.5: a captured variable
// "has one source set at every read, inside or outside the lambda: the union
// over every assignment to it in any of those bodies", and "Mutation of
// captured plain (borrowed- or value-state) locals is unaffected" (§28.3
// *Captured owned bindings*), so the lambda is legal and the write inside it
// is an assignment to the enclosing `b`: `b` is a borrow at every read after
// the lambda is formed, whether or not the lambda is ever called. Before the
// fix the closure body's effect never reached the enclosing method's flow, the
// `move b` was accepted, and the dictionary's element was freed twice.
//
// Every reject row below was MEASURED red on r30-c1 (the program compiled
// clean); the issue's repro heap-use-after-freed under ASan.
//
// per §27.5, §28.3.7, §28.8, §28.3 (v0.360)

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/run_under_asan.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

void expectRejected(const JitResult& r, const char* name = "b") {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, (std::string("`move` is not admitted on a borrow: `") + name +
            "` is a borrow and carries no obligation to transfer")
               .c_str()));
}

std::string program(const std::string& body) {
    return std::string(
               "module M; import System;\n"
               "class Pt\n"
               "  public v: int;\n"
               "  public constructor(v: int) this.v := v; end constructor;\n"
               "end Pt;\n"
               "public class Program\n"
               "  public static method Run(f: () -> bool): bool => f();\n"
               "  public static method Main(): int\n"
               "    var sum := 0;\n") +
           body +
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

const char* kDict =
    "    using var d := new OwningDictionary<string, Pt>();\n"
    "    d.Add(\"k\", new Pt(3));\n"
    "    var b: Pt? := null;\n";

}  // namespace

// ROW 1 — the issue's repro: an expression-bodied lambda, called, then
// `using var y := move b`.
BEZEL_TEST(ownership_lambda_borrow_out_capture_9795,
           called_expression_lambda_trygetvalue_then_move_is_rejected_spec_27_5) {
    expectRejected(runAotChecked(program(
        std::string(kDict) +
        "    var f := lambda() => d.TryGetValue(\"k\", out b);\n"
        "    f();\n"
        "    using var y := move b;\n"
        "    sum += y!.v;\n")));
}

// ROW 2 — the lambda is formed and NEVER called: §27.5's union is over every
// assignment "in any of those bodies", not over the executed ones.
BEZEL_TEST(ownership_lambda_borrow_out_capture_9795,
           never_called_lambda_trygetvalue_then_move_is_rejected_spec_27_5) {
    expectRejected(runAotChecked(program(
        std::string(kDict) +
        "    var f := lambda() => d.TryGetValue(\"k\", out b);\n"
        "    using var y := move b;\n"
        "    sum += y!.v;\n")));
}

// ROW 3 — a block-bodied lambda whose `out` write sits in a local initializer.
BEZEL_TEST(ownership_lambda_borrow_out_capture_9795,
           block_bodied_lambda_trygetvalue_then_move_is_rejected_spec_27_5) {
    expectRejected(runAotChecked(program(
        std::string(kDict) +
        "    var f := lambda() => do\n"
        "      var ok := d.TryGetValue(\"k\", out b);\n"
        "    end;\n"
        "    f();\n"
        "    using var y := move b;\n"
        "    sum += y!.v;\n")));
}

// ROW 4 — the write sits in an `elif` condition inside a block-bodied lambda.
BEZEL_TEST(ownership_lambda_borrow_out_capture_9795,
           elif_condition_in_lambda_trygetvalue_then_move_is_rejected_spec_27_5) {
    expectRejected(runAotChecked(program(
        std::string(kDict) +
        "    var f := lambda() => do\n"
        "      if d.Count = 0 then return 0; elif d.TryGetValue(\"k\", out b) then\n"
        "        return 1;\n"
        "      end;\n"
        "      return 2;\n"
        "    end;\n"
        "    var n := f();\n"
        "    using var y := move b;\n"
        "    sum += y!.v + n;\n")));
}

// ROW 5 — a NESTED lambda writes the capture of the outer method's local.
BEZEL_TEST(ownership_lambda_borrow_out_capture_9795,
           nested_lambda_trygetvalue_then_move_is_rejected_spec_27_5) {
    expectRejected(runAotChecked(program(
        std::string(kDict) +
        "    var f := lambda() => do\n"
        "      var g := lambda() => d.TryGetValue(\"k\", out b);\n"
        "      g();\n"
        "    end;\n"
        "    f();\n"
        "    using var y := move b;\n"
        "    sum += y!.v;\n")));
}

// ROW 6 — `OwningStack.TryPeek` (`// out is borrow`), the other builtin
// borrow `out` family.
BEZEL_TEST(ownership_lambda_borrow_out_capture_9795,
           lambda_owning_stack_trypeek_then_move_is_rejected_spec_27_5) {
    expectRejected(runAotChecked(program(
        "    using var st := new OwningStack<Pt>();\n"
        "    st.Push(new Pt(3));\n"
        "    var b: Pt? := null;\n"
        "    var f := lambda() => st.TryPeek(out b);\n"
        "    f();\n"
        "    using var y := move b;\n"
        "    sum += y!.v;\n")));
}

// ROW 7 — the non-owning collection: `Dictionary<K, V>.TryGetValue`'s `out` is
// a borrow too (stdlib §4.8), so the recipient is a borrow there as well.
BEZEL_TEST(ownership_lambda_borrow_out_capture_9795,
           lambda_dictionary_trygetvalue_then_move_is_rejected_spec_27_5) {
    expectRejected(runAotChecked(program(
        "    using var d := new Dictionary<string, Pt>();\n"
        "    var b: Pt? := null;\n"
        "    var f := lambda() => d.TryGetValue(\"k\", out b);\n"
        "    f();\n"
        "    using var y := move b;\n"
        "    sum += 1;\n")));
}

// ROW 8 — an immediately-invoked lambda (the body runs at the formation).
BEZEL_TEST(ownership_lambda_borrow_out_capture_9795,
           immediately_invoked_lambda_trygetvalue_then_move_is_rejected_spec_27_5) {
    expectRejected(runAotChecked(program(
        std::string(kDict) +
        "    var ok := (lambda() => d.TryGetValue(\"k\", out b))();\n"
        "    using var y := move b;\n"
        "    sum += y!.v;\n")));
}

// ROW 9 — the lambda is passed as an argument to a callee that invokes it.
BEZEL_TEST(ownership_lambda_borrow_out_capture_9795,
           lambda_argument_trygetvalue_then_move_is_rejected_spec_27_5) {
    expectRejected(runAotChecked(program(
        std::string(kDict) +
        "    var ok := Program.Run(lambda() => d.TryGetValue(\"k\", out b));\n"
        "    using var y := move b;\n"
        "    sum += y!.v;\n")));
}

// ROW 10 — the lambda is assigned to an existing function local.
BEZEL_TEST(ownership_lambda_borrow_out_capture_9795,
           assigned_lambda_trygetvalue_then_move_is_rejected_spec_27_5) {
    expectRejected(runAotChecked(program(
        std::string(kDict) +
        "    var f: () -> bool := lambda() => false;\n"
        "    f := lambda() => d.TryGetValue(\"k\", out b);\n"
        "    var ok := f();\n"
        "    using var y := move b;\n"
        "    sum += y!.v;\n")));
}

// ROW 11 (the one base-green control; an ASan leg a corpus case cannot
// express) — the lambda's write is legal (§27.5, §28.3 *Captured owned
// bindings*: mutation of a captured plain local is unaffected), `b` is read
// after it, and a DIFFERENT owned local is moved. 200 iterations under ASan +
// LSan: each reads its own element, nothing is freed twice or leaked. Red under
// a plausible wrong fix that rejects the `out` write inside the lambda (the
// other reading of the issue) or that marks every local the lambda mentions.
BEZEL_TEST(ownership_lambda_borrow_out_capture_9795,
           lambda_out_write_read_and_move_of_other_local_loop_asan_clean_spec_27_5) {
    const std::string src =
        "module M; import System;\n"
        "class Pt\n"
        "  public v: int;\n"
        "  public constructor(v: int) this.v := v; end constructor;\n"
        "end Pt;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var sum := 0;\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      using var d := new OwningDictionary<string, Pt>();\n"
        "      d.Add(\"k\", new Pt(i));\n"
        "      var e := new Pt(1);\n"
        "      var b: Pt? := null;\n"
        "      var f := lambda() => d.TryGetValue(\"k\", out b);\n"
        "      f();\n"
        "      using var y := move e;\n"
        "      sum += b!.v + y.v - 1;\n"
        "      i += 1;\n"
        "    end;\n"
        "    if sum = 19900 then return 0; end;\n"
        "    return 2;\n"
        "  end Main;\n"
        "end Program;\n";
    BEZEL_EXPECT_EQ(
        bezel::test::runUnderAsanValue(src, 0, "bezel_9795_lambda_out_read"),
        0);
}
