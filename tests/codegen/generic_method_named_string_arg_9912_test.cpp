// Regression tests for issue #9912 — the shape the #9912 narrow fix
// (`58d09440f`, "a named string local passed to a scalar-result generic method
// is released") left tracked on the issue: a generic method whose declared
// RESULT is a runtime-managed `string`. It leaks one string per call; its
// non-generic twin does not. (The `T`-formal-bound-to-`string` shape is NOT
// covered: admitting it turns a leak into a use-after-free when the body stores
// the value into an `Object` slot; the two controls below pin that.)
//
// WHAT THE DOCUMENTS REQUIRE.
//   * spec §28.9 (v0.361): a `string` is runtime-managed — its lifetime is
//     managed by the runtime, and the caller's own binding keeps its own
//     reference and releases it at scope end.
//   * spec §28.3 (v0.361) *The potential source set*: "`owned` parameters are
//     never sources — they are consumed into the callee and die there", so a
//     PLAIN parameter is one: the caller's reference survives the call.
//   * spec §14.1 (v0.361) *Instantiation and its site*: an instantiation of a
//     generic declaration is "the constructed type or constructed member
//     obtained by substituting type arguments for its type parameters" — the
//     specialised member is an ordinary member, so the argument accounting of
//     the generic call path must match the non-generic twin's.
//   * spec §22.2 (v0.361): "`=> expression` replaces the block", so the arrow
//     body and the block body are one method.
//
// THE DEFECT: `StringEscapeWalker::walkCallArgs` (src/codegen/
// LlvmBackend_Setup.cpp) refuses to admit a GENERIC callee whose declared
// result is neither a bare type parameter (#5300) nor a scalar primitive (the
// #9912 narrow fix), so every argument of such a call is read as an ESCAPE
// and the caller's string local's scope-end release never arms.
//
// The row runs BOTH body forms — the arrow body is INLINED into the caller
// (the callee mints the result there, #9874) and the block body is
// MONOMORPHISED into a separate function (the callee's `return` arm mints it).

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::runAotChecked;

namespace {

// The leak check: the program must run to completion, print `expected`, and
// report no LeakSanitizer / AddressSanitizer finding. Under `runAotChecked`
// the program is compiled with generated-code AddressSanitizer and run with
// `detect_leaks=1:exitcode=99`, so a leak makes the exit code 99 and the
// report text carries "LeakSanitizer".
void expectNoLeak(const std::string& method, const std::string& call,
                  const std::string& expected) {
    const std::string program =
        "module M;\n"
        "class Program\n"
        "  " + method + "\n"
        "  public static method Main(): int\n"
        "    var acc := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var p := \"p\" + i.ToString();\n"
        "      acc := acc + " + call + ";\n"
        "    end for;\n"
        "    Console.WriteLine(acc);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    auto r = runAotChecked(program);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
    std::string text;
    for (const auto& d : r.diagnostics.diagnostics()) text += d.message + "\n";
    BEZEL_EXPECT_TRUE(text.find("LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

}  // namespace

BEZEL_TEST(codegen_generic_method_named_string_arg_9912,
           string_result_named_string_arg) {
    // per §28.9, §27.5, §14.1 (v0.361): the generic method whose declared
    // result is a runtime-managed `string`. The result owns +1 (the callee
    // mints it), so it cannot keep the argument alive; the caller's local is
    // released at scope end exactly as at the non-generic twin.
    // RED without the fix: 7290 B / 400 allocations leaked over 200
    // iterations (the arrow body); the block twin leaks the same.
    expectNoLeak("public static method Get<T>(s: string, t: T): string => s;",
                 "Get<int>(p, 1).Length + p.Length", "1380\n");
    expectNoLeak("public static method Get<T>(s: string, t: T): string\n"
                 "    return s;\n"
                 "  end Get;",
                 "Get<int>(p, 1).Length + p.Length", "1380\n");
}

// BOUNDARY CONTROLS (green on the base): a `T` formal bound to `string` and
// stored into an `Object` slot must never become a use-after-free. Today this
// is a conservative LEAK (the caller's release stays unarmed); the rows run
// with LeakSanitizer off, so a leak or a clean run passes but a crash or
// heap-use-after-free fails, and pin the exact stdout. Red under the plausible wrong fix "release every T-formal
// string arg" (befc2f30f's part 2), which frees the string under the slot.
void expectNoUseAfterFree(const std::string& program,
                          const std::string& expected) {
    // Lenient: LeakSanitizer is off (a leak is tolerated and NOT pinned); the
    // generated-code AddressSanitizer is on, so a use-after-free fails the run.
    auto r = bezel::test::runAotCheckedLenient(program);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
}

BEZEL_TEST(codegen_generic_method_named_string_arg_9912,
           t_formal_string_into_object_field_is_not_a_use_after_free) {
    // per §14.1, §28.3, §28.9 (v0.361): the a06 shape.
    expectNoUseAfterFree(
        "module M;\n"
        "public class OH\n"
        "  public O: Object := 0;\n"
        "  public constructor() end constructor;\n"
        "end OH;\n"
        "class Program\n"
        "  public static method Put<T>(x: T, h: OH): int\n"
        "    h.O := x;\n"
        "    return 0;\n"
        "  end Put;\n"
        "  public static method Main(): int\n"
        "    var acc := 0;\n"
        "    var hs := new OwningArray<OH>();\n"
        "    for var i in 0..<200 do\n"
        "      var p := \"p\" + i.ToString();\n"
        "      var h := new OH();\n"
        "      acc := acc + Put<string>(p, h);\n"
        "      hs.Add(move h);\n"
        "    end for;\n"
        "    for var e in hs do acc := acc + e.O.ToString().Length; end for;\n"
        "    Console.WriteLine(acc);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n",
        "690\n");
}

BEZEL_TEST(codegen_generic_method_named_string_arg_9912,
           t_formal_string_into_object_array_is_not_a_use_after_free) {
    // per §14.1, §28.3, §28.9 (v0.361): the a23 shape.
    expectNoUseAfterFree(
        "module M;\n"
        "class Program\n"
        "  public static method Put<T>(x: T, l: Array<Object>): int\n"
        "    l.Add(x);\n"
        "    return 0;\n"
        "  end Put;\n"
        "  public static method Main(): int\n"
        "    var acc := 0;\n"
        "    var arr := new Array<Object>();\n"
        "    for var i in 0..<200 do\n"
        "      var p := \"p\" + i.ToString();\n"
        "      acc := acc + Put<string>(p, arr);\n"
        "    end for;\n"
        "    for var e in arr do acc := acc + e.ToString().Length; end for;\n"
        "    Console.WriteLine(acc);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n",
        "690\n");
}
