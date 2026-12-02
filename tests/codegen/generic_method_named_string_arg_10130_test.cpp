// Regression tests for issue #10130 — the shape #9912 part 2 left tracked:
// a named `string` local passed to a generic method at a formal declared at
// the CALLEE'S OWN type parameter, bound to `string` at the call, leaks one
// string per call. Its non-generic twin (`Get(s: string, t: int)`) is clean
// (§28.9, v0.361).
//
// WHAT THE DOCUMENTS REQUIRE.
//   * spec §28.9 (v0.361): a `string` is runtime-managed — "the type's
//     lifetime is managed by the runtime without user involvement" — and the
//     caller's own binding keeps its own reference and releases it at its
//     scope end.
//   * spec §28.3 (v0.361) *The potential source set*: "`owned` parameters are
//     never sources — they are consumed into the callee and die there", so a
//     PLAIN parameter is one: the caller's reference survives the call.
//   * spec §14.1 (v0.361) *Instantiation and its site*: an instantiation of a
//     generic declaration is "the constructed type or constructed member
//     obtained by substituting type arguments for its type parameters" — the
//     specialised member is an ordinary member, so a `T` formal bound to
//     `string` is an ordinary `string` parameter at that instantiation, and
//     the argument accounting of the generic call path must match the
//     non-generic twin's.
//   * spec §22.2 (v0.361): "`=> expression` replaces the block", so the arrow
//     body and the block body are one method.
//
// THE DEFECT. `StringEscapeWalker::walkCallArgs` (src/codegen/
// LlvmBackend_Setup.cpp) admits a generic callee for a formal declared as a
// CONCRETE `string` only (the #9912 narrow fix `58d09440f`), so a formal
// declared at the callee's own `T` was read as an ESCAPE and the caller's
// string local's scope-end release never armed.
//
// WHY THAT REFUSAL IS NOT SIMPLY LIFTED (the defect #10130 asks to fix).
// In the callee's OWN body the formal's static type is `T`, not `string`, so
// a store of it into an `Object`/interface slot is RAW — the source is not a
// `string`, so `objectStringSourceIsString` is false and the store takes no
// reference of its own. Releasing the caller's string then frees it under the
// slot: measured heap-use-after-free (the refuted attempt `befc2f30f`, part 2
// of #9912; the review is /var/tmp/bezel-scratch/r44-coord/reviews/rev-m48b.md).
// So the admission is gated on the #2952 callee-side escape summary, which
// now walks a type-parameter formal as well: the argument is a call-bounded
// borrow only when the callee provably stores the formal NOWHERE.
//
// The two boundary controls below are the shapes that must stay leak-or-clean
// and NEVER become a use-after-free: a `where T: class` formal stored into an
// `Object` field, and the same store written `x as Object`. They are green on
// the base (the conservative escape) and turn RED under the plausible wrong
// fix "release every T-formal string argument at the call" (befc2f30f's part
// 2), which freed the string under the slot. The two sibling shapes of that
// wrong fix — the plain `h.O := x` and the `Array<Object>.Add(x)` — are
// already gtest rows of the #9912 lane
// (tests/codegen/generic_method_named_string_arg_9912_test.cpp), so they are
// not repeated here; the corpus candidates for this lane carry the remaining
// controls.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::runAotChecked;

namespace {

std::string diagnosticText(const bezel::test::JitResult& r) {
    std::string text;
    for (const auto& d : r.diagnostics.diagnostics()) text += d.message + "\n";
    return text;
}

// The leak check: the program must run to completion, print `expected`, and
// report no LeakSanitizer / AddressSanitizer finding. Under `runAotChecked`
// the program is compiled with generated-code AddressSanitizer and run with
// `detect_leaks=1:exitcode=99`, so a leak makes the exit code 99 and the
// report text carries "LeakSanitizer".
void expectNoLeak(const std::string& program, const std::string& expected) {
    auto r = runAotChecked(program);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// BOUNDARY CONTROL: the shape that must never become a use-after-free.
// Lenient: LeakSanitizer is off (a leak is tolerated and NOT pinned); the
// generated-code AddressSanitizer is on, so a use-after-free fails the run
// (it aborts the program, so the exit code and the stdout both change).
void expectNoUseAfterFree(const std::string& program,
                          const std::string& expected) {
    auto r = bezel::test::runAotCheckedLenient(program);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
}

// The standard caller: a named `string` local `p` built per iteration and
// passed to `method` by `call`; the expected stdout is the sum of the 200
// lengths of "p0" … "p199" (690) plus whatever `call` adds.
std::string callerProgram(const std::string& method, const std::string& call) {
    return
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
}

}  // namespace

// The issue's own shape, in BOTH body forms: the arrow body is INLINED into
// the caller (the callee mints its result there, #9874) and the block body is
// MONOMORPHISED into a separate function.
//
// RED without the fix: 7290 B / 400 allocations leaked over 200 iterations
// (the arrow body; the block twin leaks the same). The non-generic twin
// (`Get(s: string, t: int)`) is clean on the base.
BEZEL_TEST(codegen_generic_method_named_string_arg_10130,
           t_formal_string_arg_is_released_at_its_scope_end) {
    // per §14.1, §28.3, §28.9 (v0.361): the generic method whose formal is
    // declared at the callee's own `T`, bound to `string` at this call. The
    // argument is a call-bounded borrow, so the caller's local is released at
    // its scope end exactly as at the non-generic twin.
    //
    // The row also READS the string after the call (`p.Length`), so it is not
    // a constant-bodied row: a fix that released the string at the CALL
    // instead of at the local's scope end would read it freed.
    expectNoLeak(callerProgram(
                     "public static method Get<T>(s: T, t: int): int => 0;",
                     "Get<string>(p, 1) + p.Length"),
                 "690\n");
    expectNoLeak(callerProgram(
                     "public static method Get<T>(s: T, t: int): int\n"
                     "    return 0;\n"
                     "  end Get;",
                     "Get<string>(p, 1) + p.Length"),
                 "690\n");
    // The formal PASSED ON to a LOCAL callee that keeps nothing of it: the
    // #2952 summary walks a type-parameter formal too, so the onward pass is
    // a safe read and the caller's local is still released.
    expectNoLeak(
        "module M;\n"
        "class Helper\n"
        "  public method Take<T>(v: T): int => 0;\n"
        "end Helper;\n"
        "class Program\n"
        "  public static method Keep<T>(x: T, h: Helper): int\n"
        "    return h.Take(x);\n"
        "  end Keep;\n"
        "  public static method Main(): int\n"
        "    var acc := 0;\n"
        "    var h := new Helper();\n"
        "    for var i in 0..<200 do\n"
        "      var p := \"p\" + i.ToString();\n"
        "      acc := acc + Keep<string>(p, h) + p.Length;\n"
        "    end for;\n"
        "    Console.WriteLine(acc);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n",
        "690\n");
}

// The MUST-NOT-DOUBLE-FREE shape: the string local is still USED after the
// generic call that takes it at a `T` formal bound to `string`. A fix that
// released the string at the call (instead of at the local's scope end) would
// free it under the later read; a fix that released it twice would abort with
// "refcount over-release (string)".
//
// RED without the fix for the same reason as the row above (the leak); the
// point of the row is that it stays GREEN with the fix.
BEZEL_TEST(codegen_generic_method_named_string_arg_10130,
           t_formal_string_arg_is_still_usable_after_the_call) {
    expectNoLeak(callerProgram(
                     "public static method Get<T>(s: T, t: int): int => 0;",
                     "Get<string>(p, 1) + p.Length + p.Length"),
                 "1380\n");
    expectNoLeak(callerProgram(
                     "public static method Get<T>(s: T, t: int): int\n"
                     "    return 0;\n"
                     "  end Get;",
                     "Get<string>(p, 1) + p.Length + p.Length"),
                 "1380\n");
}

// BOUNDARY CONTROLS (green on the base): a `T` formal bound to `string` and
// stored into an `Object` slot must never become a use-after-free. Today this
// is a conservative LEAK (the caller's release stays unarmed); the rows run
// with LeakSanitizer off, so a leak or a clean run passes but a crash or a
// heap-use-after-free fails, and the exact stdout is pinned. They turn RED
// under the plausible wrong fix "release every T-formal string argument"
// (befc2f30f's part 2), which freed the string under the slot.
BEZEL_TEST(codegen_generic_method_named_string_arg_10130,
           t_formal_string_into_object_field_is_not_a_use_after_free) {
    // per §14.1, §28.3, §28.9 (v0.361): the a22 shape — a `where T: class`
    // formal stored into an `Object` field.
    expectNoUseAfterFree(
        "module M;\n"
        "public class OH\n"
        "  public O: Object := 0;\n"
        "  public constructor() end constructor;\n"
        "end OH;\n"
        "class Program\n"
        "  public static method Put<T>(x: T, h: OH): int where T: class\n"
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

BEZEL_TEST(codegen_generic_method_named_string_arg_10130,
           t_formal_string_as_object_into_object_field_is_not_a_use_after_free) {
    // per §14.1, §28.3, §28.9 (v0.361): the a25 shape — the same store
    // written `x as Object`.
    expectNoUseAfterFree(
        "module M;\n"
        "public class OH\n"
        "  public O: Object := 0;\n"
        "  public constructor() end constructor;\n"
        "end OH;\n"
        "class Program\n"
        "  public static method Put<T>(x: T, h: OH): int\n"
        "    h.O := x as Object;\n"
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
