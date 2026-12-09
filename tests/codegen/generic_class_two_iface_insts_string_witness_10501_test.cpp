// Regression tests for issue #10501: a generic class that lists one generic
// interface at two instantiations (`G2<X>: IGet<X>, IGet<int>`) dispatched a
// call through the `IGet<string>` view of `G2<string>` to the WRONG witness
// (`Get(x: int)`), whose result the caller then released as a string.
//
// WHAT THE DOCUMENTS REQUIRE.
//   * spec §11.1 (v0.361): "A generic interface may be listed at **two or
//     more instantiations**"; "§11.2's matching rule is applied once per
//     obligation, each under its own instantiation's substitution", so
//     `IGet<string>.Get` at `X = string` is `Get(x: X)` and `IGet<int>.Get`
//     is `Get(x: int)` (§14.2 *Interface conformance*).
//   * spec §28.9 (v0.361): the runtime terminates on a refcount over-release,
//     which a correct program never reaches.
//
// THE DEFECT (MEASURED on r30-c1 under ASan): "refcount over-release
// (string)". Pass D emits one itab per concrete instantiation (#5115) only for
// a class whose bases are concrete; the erased `G2<X>` has `IGet<X>`, not
// concrete, so it emitted only the `IGet<int>` witness, and the specialized
// `G2<string>` itab copied it. The `IGet<string>` view's lookup
// (bz_itable_lookup_inst) fell back to that single itab and ran
// `Get(x: int)` with a string argument.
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
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    if (sawSummary || r.exitCode != 0) std::cerr << text;
}

}  // namespace

BEZEL_TEST(codegen_generic_class_two_iface_insts_string_witness_10501,
           issue_repro_string_witness_through_igetstring) {
    // per §14.2, §11.1, §28.9 (v0.361): the issue's repro (block bodies),
    // looped, with both views of one object. `IGet<string>` runs
    // `Get(x: X)` ("x", length 1), `IGet<int>` runs `Get(x: int)` (21 * 2 =
    // 42). (A NAMED string argument returned through a generic implementer
    // is the separate #10494.)
    expectCleanRun(
        "module M;\n"
        "public interface IGet<T>\n"
        "  method Get(x: T): T;\n"
        "end IGet;\n"
        "public class G2<X>: IGet<X>, IGet<int>\n"
        "  public method Get(x: X): X\n"
        "    return x;\n"
        "  end Get;\n"
        "  public method Get(x: int): int\n"
        "    return x * 2;\n"
        "  end Get;\n"
        "end G2;\n"
        "public class Prog\n"
        "  static method DI(e: IGet<string>): string\n"
        "    return e.Get(\"x\");\n"
        "  end DI;\n"
        "  static method DN(e: IGet<int>): int\n"
        "    return e.Get(21);\n"
        "  end DN;\n"
        "  public static method Main()\n"
        "    var acc := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var g := new G2<string>();\n"
        "      acc := acc + DI(g).Length + DN(g);\n"
        "    end for;\n"
        "    Console.WriteLine(acc);\n"
        "  end Main;\n"
        "end Prog;\n",
        "8600\n");
}

BEZEL_TEST(codegen_generic_class_two_iface_insts_string_witness_10501,
           iget_string_view_bound_to_a_local) {
    // per §14.2, §11.2 (v0.361): the same dispatch through a local of the
    // `IGet<string>` interface type (the call is an interface-typed receiver,
    // not a parameter), the result consumed by a string operation.
    expectCleanRun(
        "module M;\n"
        "public interface IGet<T>\n"
        "  method Get(x: T): T;\n"
        "end IGet;\n"
        "public class G2<X>: IGet<X>, IGet<int>\n"
        "  public method Get(x: X): X\n"
        "    return x;\n"
        "  end Get;\n"
        "  public method Get(x: int): int\n"
        "    return x * 2;\n"
        "  end Get;\n"
        "end G2;\n"
        "public class Prog\n"
        "  public static method Main()\n"
        "    var acc := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var e: IGet<string> := new G2<string>();\n"
        "      var r := e.Get(\"x\") + \"!\";\n"
        "      acc := acc + r.Length;\n"
        "    end for;\n"
        "    Console.WriteLine(acc);\n"
        "  end Main;\n"
        "end Prog;\n",
        "400\n");
}

BEZEL_TEST(codegen_generic_class_two_iface_insts_string_witness_10501,
           second_instantiation_at_a_different_value_type) {
    // per §14.2, §11.2 (v0.361): the same class shape at `X = long`: the two
    // views reach two different witnesses ("long" doubled by `Get(x: X)`
    // being the identity, the `int` one multiplying by two).
    expectCleanRun(
        "module M;\n"
        "public interface IGet<T>\n"
        "  method Get(x: T): T;\n"
        "end IGet;\n"
        "public class G2<X>: IGet<X>, IGet<int>\n"
        "  public method Get(x: X): X\n"
        "    return x;\n"
        "  end Get;\n"
        "  public method Get(x: int): int\n"
        "    return x * 2;\n"
        "  end Get;\n"
        "end G2;\n"
        "public class Prog\n"
        "  public static method Main()\n"
        "    var acc: long := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var g := new G2<long>();\n"
        "      var a: IGet<long> := g;\n"
        "      var b: IGet<int> := g;\n"
        "      acc := acc + a.Get(5000000000L) + b.Get(1);\n"
        "    end for;\n"
        "    Console.WriteLine(acc);\n"
        "  end Main;\n"
        "end Prog;\n",
        "1000000000400\n");
}
