// §22.6 *Lambda-literal arguments*, v0.390: "The lambda's parameters take the
// candidate's (substituted) parameter types", and "A lambda whose body contributes
// no return binding (§14.5 phase 2 — a collection-literal body) has no inferred
// return type. The candidate is applicable at the position when its substituted
// return slot is closed and admits the literal (§15.4)".
//
// A lambda without a parameter to infer was typed once, at the member declared
// first, and kept that typing whichever member the call selected: the element
// check (§5.1) spoke for a candidate that lost, and the selected one read a
// literal laid out for the other's element type.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// A program around `Program.Run(): int`, called fifty times.
std::string program(const std::string& declarations, const std::string& run) {
    return R"(
module M;
class Triv
  public constructor() end constructor;
end Triv;
)" + declarations + R"(
class Program
  static method Run(): int
    )" + run + R"(
  end Run;
  public static method Main()
    var n := 0;
    for var i in 0..<50 do n := n + Run(); end;
    Console.WriteLine(n);
  end Main;
end Program;
)";
}

bool prints(const std::string& declarations, const std::string& run,
            const std::string& total) {
    const auto r = runAot(program(declarations, run));
    return r.ran && r.exitCode == 0 && r.stdoutText == total + "\n";
}

// No member is applicable: `callee` is the name the message gives the call.
bool refused(const std::string& declarations, const std::string& run,
             const std::string& callee) {
    const auto r = runAot(program(declarations, run));
    const std::string message = "no overload of `" + callee + "` is applicable";
    return failedAtCompileTimeWithRealLocation(r) &&
           diagnosticMessageContains(r, message.c_str());
}

// Two members that differ in the element type and in the type of `k`. The first
// sums an `Array<int>`: `[1, 2]` gives 1 + 2 + 2. The second takes the length of
// a string: `["sss"]` gives 3.
std::string picks(const std::string& head, const std::string& tail,
                  const std::string& member) {
    return head + "\n  public " + member +
           " Pick(f: () -> owned Array<int>, k: string): int\n"
           "    using var z := f();\n"
           "    return z[0] + z[1] + z.Count;\n"
           "  end Pick;\n"
           "  public " + member +
           " Pick(f: () -> owned Array<string>, k: int): int\n"
           "    using var z := f();\n"
           "    return z[0].Length;\n"
           "  end Pick;\n" + tail + "\n";
}

const char* const kBox =
    "class Box\n"
    "  public N: int := 0;\n"
    "  public constructor(f: () -> owned Array<int>, k: string)\n"
    "    using var z := f();\n"
    "    N := z[0] + z[1] + z.Count;\n"
    "  end constructor;\n"
    "  public constructor(f: () -> owned Array<string>, k: int)\n"
    "    using var z := f();\n"
    "    N := z[0].Length;\n"
    "  end constructor;\n"
    "end Box;\n";

}  // namespace

// The call selects the member declared second; the literal is typed for it.
BEZEL_TEST(overload_lambda_literal_candidate_row, selected_member_types_the_literal_22_6) {
    const std::string hp = picks("class Hp", "end Hp;", "static method");
    BEZEL_EXPECT_TRUE(prints(hp, "return Hp.Pick(lambda() => [\"sss\"], 1);", "150"));
    const std::string ext = picks("extension Triv", "end;", "method");
    BEZEL_EXPECT_TRUE(prints(
        ext, "using var t := new Triv(); return t.Pick(lambda() => [\"sss\"], 1);", "150"));
    BEZEL_EXPECT_TRUE(prints(
        kBox, "using var b := new Box(lambda() => [\"sss\"], 1); return b.N;", "150"));
}

// The selected member's element type does not take the element (§5.1). The
// literal used to pass at the first member's and run as the second's.
BEZEL_TEST(overload_lambda_literal_candidate_row, selected_member_refuses_the_element_5_1) {
    const std::string hp = picks("class Hp", "end Hp;", "static method");
    BEZEL_EXPECT_TRUE(refused(hp, "return Hp.Pick(lambda() => [1, 2], 1);", "Pick"));
    const std::string ext = picks("extension Triv", "end;", "method");
    BEZEL_EXPECT_TRUE(refused(
        ext, "using var t := new Triv(); return t.Pick(lambda() => [1, 2], 1);", "Pick"));
    BEZEL_EXPECT_TRUE(refused(
        kBox, "using var b := new Box(lambda() => [1, 2], 1); return b.N;", "new Box"));
}

// The element width is the selected member's: `[1, 2]` as `Array<int>`, where the
// member declared first would take `Array<long>`.
BEZEL_TEST(overload_lambda_literal_candidate_row, selected_member_lays_out_the_literal_22_6) {
    const std::string hp =
        "class Hp\n"
        "  public static method Wide(f: () -> owned Array<long>, k: int): int => 100;\n"
        "  public static method Wide(f: () -> owned Array<int>, k: string): int\n"
        "    using var z := f();\n"
        "    return z[0] + z[1] + z.Count;\n"
        "  end Wide;\n"
        "end Hp;\n";
    BEZEL_EXPECT_TRUE(prints(hp, "return Hp.Wide(lambda() => [1, 2], \"a\");", "250"));
    const std::string box =
        "class Box\n"
        "  public N: int := 0;\n"
        "  public constructor(f: () -> owned Array<long>, k: int) N := 100; end constructor;\n"
        "  public constructor(f: () -> owned Array<int>, k: string)\n"
        "    using var z := f();\n"
        "    N := z[0] + z[1] + z.Count;\n"
        "  end constructor;\n"
        "end Box;\n";
    BEZEL_EXPECT_TRUE(prints(
        box, "using var b := new Box(lambda() => [1, 2], \"a\"); return b.N;", "250"));
}

namespace {

// Two members `Pick(f: <slot>)` in either order. Each returns what its body says.
bool picksInBothOrders(const std::string& first, const std::string& second,
                       const std::string& call, const std::string& total) {
    const auto hp = [](const std::string& a, const std::string& b) {
        return "class Hp\n  public static method Pick(" + a +
               "  public static method Pick(" + b + "end Hp;\n";
    };
    return prints(hp(first, second), "return Hp.Pick(" + call + ");", total) &&
           prints(hp(second, first), "return Hp.Pick(" + call + ");", total);
}

// A member that counts what its callback returns, and one that is never selected.
std::string counts(const std::string& params, const std::string& target,
                   const std::string& args = "") {
    return "f: (" + params + ") -> owned " + target +
           "): int\n    using var z := f(" + args +
           ");\n    return z.Count;\n  end Pick;\n";
}
std::string loses(const std::string& slot) { return "f: " + slot + "): int => 100;\n"; }

}  // namespace

// "The candidate is applicable at the position when its substituted return slot
// is closed and admits the literal (§15.4)". A primitive, a class, a task and an
// interface admit none, and the dictionary form "targets only" the dictionaries.
// One candidate is left, whichever is declared first.
BEZEL_TEST(overload_lambda_literal_candidate_row, slot_without_a_literal_drops_out_15_4) {
    for (const char* slot : {"() -> int", "() -> string", "() -> Task<int>",
                             "() -> owned Triv", "() -> IEnumerable<int>",
                             "() -> [3]int", "() -> ()"})
        BEZEL_EXPECT_TRUE(picksInBothOrders(counts("", "Array<int>"), loses(slot),
                                            "lambda() => [1, 2]", "100"));
    BEZEL_EXPECT_TRUE(picksInBothOrders(
        counts("", "Dictionary<string, int>"), loses("() -> owned Array<string>"),
        "lambda() => [\"a\": 1, \"b\": 2]", "100"));
    BEZEL_EXPECT_TRUE(picksInBothOrders(
        counts("", "Array<string>"), loses("() -> owned Dictionary<string, int>"),
        "lambda() => [\"a\", \"b\"]", "100"));
    BEZEL_EXPECT_TRUE(picksInBothOrders(counts("int", "Array<int>", "4"),
                                        loses("(int) -> int"),
                                        "lambda(i) => [i, i * i]", "100"));
}

// A written parameter type fits a value-typed slot by identity alone (§27.1.1),
// so the second candidate is not applicable though its return slot is the same.
BEZEL_TEST(overload_lambda_literal_candidate_row, written_parameter_decides_27_1_1) {
    BEZEL_EXPECT_TRUE(picksInBothOrders(
        counts("int", "Array<int>", "4"), loses("(string) -> owned Array<int>"),
        "lambda(x: int) => [x, x + 1]", "100"));
    BEZEL_EXPECT_TRUE(picksInBothOrders(
        counts("Triv", "Array<int>", "new Triv()"), loses("(Triv?) -> owned Array<int>"),
        "lambda(t: Triv) => [1, 2]", "100"));
    BEZEL_EXPECT_TRUE(picksInBothOrders(counts("int", "Array<int>", "4"),
                                        loses("(int) -> string"),
                                        "lambda(x: int) => [x, x]", "100"));
}

// "The lambda's parameters take the candidate's (substituted) parameter types and
// the body is typed": `int` has no `Length`, whichever member was typed first.
BEZEL_TEST(overload_lambda_literal_candidate_row, each_candidate_types_the_body_afresh_22_6) {
    BEZEL_EXPECT_TRUE(picksInBothOrders(
        counts("string", "Array<int>", "\"abc\""), loses("(int) -> owned Array<int>"),
        "lambda(x) => [1, x.Length]", "100"));
    BEZEL_EXPECT_TRUE(picksInBothOrders(
        "f: (string) -> int): int => f(\"ab\");\n", loses("(int) -> int"),
        "lambda(x) => x.Trim().Length", "100"));
}
