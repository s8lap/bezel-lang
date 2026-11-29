// Spec-derived regression tests for issue #9877: a lambda that writes through a
// `ref` / `out` ARGUMENT into a captured binding that is already OWNED.
//
// §28.3 *Captured owned bindings* (v0.360): "Inside a closure, a captured
// owned binding — an owned local or `owned` parameter of the enclosing body —
// is uniformly in borrow state: reads borrow ..., and assignment to it, a
// marked transfer from it, an explicit `Dispose()` or discard of it, and every
// other owned-consuming use of it are compile errors — a closure cannot
// consume, reassign, or dispose a captured owned binding". §22.3: `ref` /
// `out` arguments "may not name a location of owned state"; a `ref` / `out`
// write is the second spelling of `b := e`, so it reaches the same rule and
// the same diagnostic as the `:=` form (§28.3.3 *State match on reassignment*
// rule 1, §28.3.8 provenance clause 1).
//
// MEASURED on r30-c1: `b := new Pt(5); var f := lambda() =>
// d.TryGetValue("k", out b); f(); sum += b!.v;` over an OwningDictionary
// compiled clean and is an ASan heap-use-after-free at the dictionary's
// dispose (the closure's borrow write drops the owned `Pt(5)` and `b`'s scope
// end disposes the dictionary's element). The `:=` spelling (`lambda() => do
// b := o; end`) is already rejected; each reject row below was MEASURED red
// (compiled clean) on r30-c1.
//
// per §28.3, §22.3, §28.3.3, §28.3.8 (v0.360)

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/run_under_asan.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

void expectCapturedAssignRejected(const JitResult& r, const char* name = "b") {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, (std::string("cannot assign to captured owned binding `") + name +
            "` inside a closure")
               .c_str()));
}

std::string program(const std::string& members, const std::string& body) {
    return std::string(
               "module M; import System;\n"
               "class Pt\n"
               "  public v: int;\n"
               "  public constructor(v: int) this.v := v; end constructor;\n"
               "end Pt;\n"
               "public class Program\n") +
           members +
           "  public static method Main(): int\n"
           "    var sum := 0;\n" +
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

// ROW 1 — the issue's repro: `b` is owned before the lambda is formed, the
// lambda's `out b` writes the dictionary's element into it.
BEZEL_TEST(ownership_lambda_out_arg_into_owned_capture_9877,
           borrow_out_write_into_captured_owned_local_is_rejected_spec_28_3) {
    expectCapturedAssignRejected(runAotChecked(program(
        "",
        std::string(kDict) +
            "    b := new Pt(5);\n"
            "    var f := lambda() => d.TryGetValue(\"k\", out b);\n"
            "    var ok := f();\n"
            "    sum += b!.v;\n")));
}

// ROW 2 — block-bodied lambda, a bare statement call.
BEZEL_TEST(ownership_lambda_out_arg_into_owned_capture_9877,
           borrow_out_write_in_block_lambda_into_captured_owned_local_is_rejected_spec_28_3) {
    expectCapturedAssignRejected(runAotChecked(program(
        "",
        std::string(kDict) +
            "    b := new Pt(5);\n"
            "    var f := lambda() => do\n"
            "      var ok := d.TryGetValue(\"k\", out b);\n"
            "    end;\n"
            "    f();\n"
            "    sum += b!.v;\n")));
}

// ROW 3 — a USER method's plain `out` parameter: the rule is about the write
// location, not about the callee being a builtin borrow-out.
BEZEL_TEST(ownership_lambda_out_arg_into_owned_capture_9877,
           user_out_param_write_into_captured_owned_local_is_rejected_spec_28_3) {
    expectCapturedAssignRejected(runAotChecked(program(
        "  public static method Fill(out p: Pt?) p := null; end Fill;\n",
        "    var b: Pt? := null;\n"
        "    b := new Pt(5);\n"
        "    var f := lambda() => do Fill(out b); end;\n"
        "    f();\n")));
}

// ROW 4 — a `ref` argument naming the captured owned binding (the callee may
// store through the location).
BEZEL_TEST(ownership_lambda_out_arg_into_owned_capture_9877,
           ref_arg_into_captured_owned_local_is_rejected_spec_28_3) {
    expectCapturedAssignRejected(runAotChecked(program(
        "  public static method Bump(ref p: Pt?) p := null; end Bump;\n",
        "    var b: Pt? := null;\n"
        "    b := new Pt(5);\n"
        "    var f := lambda() => do Bump(ref b); end;\n"
        "    f();\n")));
}

// ROW 5 — the `out owned` family: `OwningStack.TryPop(out item)` writes an
// OWNED value into a captured owned binding, dropping the one it held.
BEZEL_TEST(ownership_lambda_out_arg_into_owned_capture_9877,
           owning_trypop_out_into_captured_owned_local_is_rejected_spec_28_3) {
    expectCapturedAssignRejected(runAotChecked(program(
        "",
        "    using var s := new OwningStack<Pt>();\n"
        "    s.Push(new Pt(3));\n"
        "    var b: Pt? := null;\n"
        "    b := new Pt(5);\n"
        "    var f := lambda() => s.TryPop(out b);\n"
        "    var ok := f();\n")));
}

// ROW 6 — the `owned` PARAMETER half of "an owned local or `owned` parameter of
// the enclosing body".
BEZEL_TEST(ownership_lambda_out_arg_into_owned_capture_9877,
           borrow_out_write_into_captured_owned_parameter_is_rejected_spec_28_3) {
    const std::string src =
        "module M; import System;\n"
        "class Pt\n"
        "  public v: int;\n"
        "  public constructor(v: int) this.v := v; end constructor;\n"
        "end Pt;\n"
        "public class Program\n"
        "  public static method Run(owned p: Pt?): int\n"
        "    using var d := new OwningDictionary<string, Pt>();\n"
        "    d.Add(\"k\", new Pt(3));\n"
        "    var f := lambda() => d.TryGetValue(\"k\", out p);\n"
        "    var ok := f();\n"
        "    return 0;\n"
        "  end Run;\n"
        "  public static method Main(): int\n"
        "    return Run(new Pt(1));\n"
        "  end Main;\n"
        "end Program;\n";
    expectCapturedAssignRejected(runAotChecked(src), "p");
}

// ROW 7 — a NESTED lambda: the innermost closure writes the owned binding of
// the enclosing METHOD.
BEZEL_TEST(ownership_lambda_out_arg_into_owned_capture_9877,
           nested_lambda_out_write_into_captured_owned_local_is_rejected_spec_28_3) {
    expectCapturedAssignRejected(runAotChecked(program(
        "  public static method Fill(out p: Pt?) p := null; end Fill;\n",
        "    var b: Pt? := null;\n"
        "    b := new Pt(5);\n"
        "    var f := lambda() => do\n"
        "      var g := lambda() => do Fill(out b); end;\n"
        "      g();\n"
        "    end;\n"
        "    f();\n")));
}

// ROW 8 (base-green control; an ASan leg a corpus case cannot express) — the
// three admitted shapes of the same write, 200 iterations under ASan + LSan:
// `out` into a captured BORROWED binding (still unset, so it takes the
// borrow), `out` into a binding declared INSIDE the lambda, and `out` into a
// NON-captured local. Red under a wrong fix that rejects every `out` write in
// a lambda or every `out` write to a captured binding.
BEZEL_TEST(ownership_lambda_out_arg_into_owned_capture_9877,
           admitted_out_writes_in_lambda_loop_asan_clean_spec_28_3) {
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
        "      d.Add(\"k\", new Pt(3));\n"
        "      var cap: Pt? := null;\n"
        "      var f := lambda() => d.TryGetValue(\"k\", out cap);\n"
        "      var ok := f();\n"
        "      var g := lambda() => do\n"
        "        var inner: Pt? := null;\n"
        "        var ok2 := d.TryGetValue(\"k\", out inner);\n"
        "        sum += inner!.v;\n"
        "      end;\n"
        "      g();\n"
        "      var plain: Pt? := null;\n"
        "      var ok3 := d.TryGetValue(\"k\", out plain);\n"
        "      sum += cap!.v + plain!.v;\n"
        "      i += 1;\n"
        "    end;\n"
        "    if sum = 1800 then return 0; end;\n"
        "    return 2;\n"
        "  end Main;\n"
        "end Program;\n";
    BEZEL_EXPECT_EQ(bezel::test::runUnderAsanValue(
                        src, 0, "bezel_9877_lambda_admitted_out_writes"),
                    0);
}
