// Regression tests for issue #9921: an EXPRESSION-bodied (arrow) method whose
// declared result is `string` / `string?`, SPECIALISED by
// `buildSpecializedMethodFn` (an interface slot of a generic class, a virtual
// generic method), handed its caller a +0 borrow the caller released as a +1.
//
// WHAT THE DOCUMENTS REQUIRE.
//   * spec §22.2 (v0.361): "`=> expression` replaces the block" -- the arrow
//     body IS the method's `return` operand, so it hands back what
//     `return <expr>;` hands back.
//   * spec §28.9 (v0.361): a returned `string` is the caller's own reference
//     (the caller releases it once after its use); the runtime terminates on a
//     refcount over-release, which a correct program never reaches.
//
// THE DEFECT (MEASURED on r30-c1 under ASan, 200 iterations): the arrow arm of
// `buildSpecializedMethodFn` had the closure +1 mint (#8141) but not the
// string mint that emitMethodBody's arrow arm (#694) and the block twin's
// `return` both take, while the caller's `isUserMethodStringReturnCall`
// releases every declared-`string` user-method result. A borrow body
// (`=> _s`) was released once too often: "refcount over-release (string)".
//
// Rows go through `runAotChecked` (generated-code ASan), loop 200x and assert
// stdout; a leak or an ASan report fails the row.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "test_harness.hpp"

#include <iostream>
#include <string>

using bezel::test::runAotChecked;

namespace {

std::string diagnosticText(const bezel::test::JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// Clean run, exact stdout, and no sanitizer report.
void expectCleanRun(const std::string& program, const std::string& out) {
    auto r = runAotChecked(program);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    unsigned long long bytes = 0, allocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, bytes, allocs);
    BEZEL_EXPECT_FALSE(sawSummary);
    BEZEL_EXPECT_TRUE(text.find("LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    if (sawSummary || r.exitCode != 0) std::cerr << text;
}

// Sum of the lengths of "b0" .. "b199": 10*2 + 90*3 + 100*4.
const char* const kSum = "690\n";

const std::string kBox =
    "module P;\n"
    "public class Box\n"
    "  public Name: string;\n"
    "  public constructor(n: string) Name := n; end constructor;\n"
    "end Box;\n";

}  // namespace

BEZEL_TEST(codegen_generic_specialized_arrow_string_return_9921,
           interface_slot_of_generic_class_issue_repro_1) {
    // per §22.2, §28.9 (v0.361): the issue's repro 1
    expectCleanRun(
        kBox +
            "public interface IName\n"
            "  method Name(): string;\n"
            "end IName;\n"
            "public class NH<T>: IName\n"
            "  private _s: string;\n"
            "  public constructor(s: string) _s := s; end constructor;\n"
            "  public method Name(): string => _s;\n"
            "end NH;\n"
            "public class Program\n"
            "  public static method Main(): int\n"
            "    var acc := 0;\n"
            "    for var i in 0..<200 do\n"
            "      var b := new Box(\"b\" + i.ToString());\n"
            "      var n: IName := new NH<int>(b.Name);\n"
            "      acc := acc + n.Name().Length;\n"
            "    end for;\n"
            "    Console.WriteLine(acc);\n"
            "    return 0;\n"
            "  end Main;\n"
            "end Program;\n",
        kSum);
}

BEZEL_TEST(codegen_generic_specialized_arrow_string_return_9921,
           virtual_generic_method_issue_repro_2) {
    // per §22.2, §28.9, §14.1 (v0.361): the issue's repro 2
    expectCleanRun(
        kBox +
            "public class Base\n"
            "  protected _s: string;\n"
            "  public constructor(s: string) _s := s; end constructor;\n"
            "  public virtual method Get<T>(t: T): string => _s;\n"
            "end Base;\n"
            "public class Der: Base\n"
            "  public constructor(s: string) base(s); end constructor;\n"
            "  public override method Get<T>(t: T): string => _s;\n"
            "end Der;\n"
            "public class Program\n"
            "  public static method Main(): int\n"
            "    var acc := 0;\n"
            "    for var i in 0..<200 do\n"
            "      var b := new Box(\"b\" + i.ToString());\n"
            "      var d: Base := new Der(b.Name);\n"
            "      acc := acc + d.Get<int>(1).Length;\n"
            "    end for;\n"
            "    Console.WriteLine(acc);\n"
            "    return 0;\n"
            "  end Main;\n"
            "end Program;\n",
        kSum);
}

BEZEL_TEST(codegen_generic_specialized_arrow_string_return_9921,
           interface_slot_of_generic_class_nullable_string_result) {
    // per §22.2, §28.9 (v0.361): the `string?` twin of repro 1 (the mint's
    // nullable-string half, #2262)
    expectCleanRun(
        kBox +
            "public interface IName\n"
            "  method Name(): string?;\n"
            "end IName;\n"
            "public class NH<T>: IName\n"
            "  private _s: string;\n"
            "  public constructor(s: string) _s := s; end constructor;\n"
            "  public method Name(): string? => _s;\n"
            "end NH;\n"
            "public class Program\n"
            "  public static method Main(): int\n"
            "    var acc := 0;\n"
            "    for var i in 0..<200 do\n"
            "      var b := new Box(\"b\" + i.ToString());\n"
            "      var n: IName := new NH<int>(b.Name);\n"
            "      acc := acc + (n.Name() ?? \"\").Length;\n"
            "    end for;\n"
            "    Console.WriteLine(acc);\n"
            "    return 0;\n"
            "  end Main;\n"
            "end Program;\n",
        kSum);
}
