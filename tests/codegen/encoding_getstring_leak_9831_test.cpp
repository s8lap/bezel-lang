// Codegen - #9831 / stdlib §3.2 + spec §28.9 (v0.360).
//
// THE DEFECT. `Encoding.GetString(bytes)` returns a fresh +1 managed `string`
// (tryLowerEncodingCall's one-argument arm -> bz_encoding_*_get_string ->
// rc := 1). The +1 producer predicate (isPlusOneStringProducer) did not
// recognise it, so the consumer took the BORROW reading: a bound result was
// retained on top of the producer's reference and the producer's reference
// was never dropped. A 200-iteration `var s: string := enc.GetString(b);` loop
// leaked 6400 B in 200 objects (+ 600 B indirect) under LeakSanitizer.
//
// THE FIX. isPlusOneStringProducer recognises the one-argument `GetString`
// whose receiver is the literal singleton `Encoding.UTF8|UTF16|UTF32|ASCII` or
// an Encoding-typed value, in both the `.` and the `?.` spelling (the `?.`
// lowering runs the `.` twin on its non-null path, so the minted string is the
// same). The receiver gate is the one tryLowerEncodingCall uses.
//
// THE ORACLE. `runAotChecked`: the real AOT path with generated-code
// AddressSanitizer and LeakSanitizer on. Every row asserts the program's
// output, a clean ASan report (a double release or a use-after-free shows up
// there), and zero LeakSanitizer bytes.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// A `Program` class with a `Main` that runs `body` (statements) and returns 0.
std::string program(const std::string& helpers, const std::string& body) {
    return "module M;\n"
           "import System;\n"
           "import System.Text;\n"
           "public class Program\n" +
           helpers +
           "  public static method Main(): int\n" +
           body +
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

void expectClean(const std::string& src, const std::string& out) {
    JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    assertNoLeak(r);
}

}  // namespace

// The issue's repro (the `.` spelling on a bound literal singleton receiver):
// 200 bound results of `Encoding.UTF8.GetString(bytes)`, each read once.
// Spec: stdlib §3.2 (GetString returns a new string), §28.9 (single owner).
BEZEL_TEST(encoding_getstring_leak_9831, literal_singleton_bound_200x_spec_28_9) {
    expectClean(program("",
        "    var total := 0;\n"
        "    for var i in 0 ..< 200 do\n"
        "      using var b := Encoding.UTF8.GetBytes(\"abc\");\n"
        "      var s: string := Encoding.UTF8.GetString(b);\n"
        "      total := total + s.Length;\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"),
        "600\n");
}

// The variable receiver: an `Encoding`-typed local (the #7028 shape), 200x.
BEZEL_TEST(encoding_getstring_leak_9831, encoding_typed_local_bound_200x_spec_28_9) {
    expectClean(program("",
        "    var enc: Encoding := Encoding.UTF8;\n"
        "    var total := 0;\n"
        "    for var i in 0 ..< 200 do\n"
        "      using var b := enc.GetBytes(\"abc\");\n"
        "      var s: string := enc.GetString(b);\n"
        "      total := total + s.Length;\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"),
        "600\n");
}

// The four singletons, each decoding its own encoded bytes: the producer
// predicate does not depend on which decoder runs.
BEZEL_TEST(encoding_getstring_leak_9831, all_four_encodings_spec_3_2) {
    expectClean(program("",
        "    var total := 0;\n"
        "    for var i in 0 ..< 50 do\n"
        "      using var a := Encoding.UTF8.GetBytes(\"abc\");\n"
        "      var sa: string := Encoding.UTF8.GetString(a);\n"
        "      using var u := Encoding.UTF16.GetBytes(\"abc\");\n"
        "      var su: string := Encoding.UTF16.GetString(u);\n"
        "      using var w := Encoding.UTF32.GetBytes(\"abc\");\n"
        "      var sw: string := Encoding.UTF32.GetString(w);\n"
        "      using var c := Encoding.ASCII.GetBytes(\"abc\");\n"
        "      var sc: string := Encoding.ASCII.GetString(c);\n"
        "      total := total + sa.Length + su.Length + sw.Length + sc.Length;\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"),
        "600\n");
}

// The result is RETURNED from a method and PASSED to a method: the producer
// reference is transferred to the caller and then discharged exactly once.
BEZEL_TEST(encoding_getstring_leak_9831, returned_and_passed_spec_28_9) {
    expectClean(program(
        "  public static method Decode(e: Encoding, b: Array<byte>): string\n"
        "    return e.GetString(b);\n"
        "  end Decode;\n"
        "  public static method Len(s: string): int\n"
        "    return s.Length;\n"
        "  end Len;\n",
        "    var total := 0;\n"
        "    for var i in 0 ..< 200 do\n"
        "      using var b := Encoding.UTF8.GetBytes(\"abc\");\n"
        "      total := total + Len(Encoding.UTF8.GetString(b));\n"
        "      var d := Decode(Encoding.UTF8, b);\n"
        "      total := total + d.Length;\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"),
        "1200\n");
}

// The `?.` spelling on an `Encoding?` receiver that HOLDS a value (§7.5): the
// same producer as the `.` spelling, 200x, bound and read.
BEZEL_TEST(encoding_getstring_leak_9831, nullable_receiver_non_null_200x_spec_7_5) {
    expectClean(program("",
        "    var e: Encoding? := Encoding.UTF8;\n"
        "    var total := 0;\n"
        "    for var i in 0 ..< 200 do\n"
        "      using var b := Encoding.UTF8.GetBytes(\"abc\");\n"
        "      var s: string? := e?.GetString(b);\n"
        "      total := total + (s ?? \"\").Length;\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"),
        "600\n");
}

// Control (base-green by design): a NULL `Encoding?` receiver reads nothing
// (§7.5), so the bound result is null and nothing is minted or leaked.
BEZEL_TEST(encoding_getstring_leak_9831, nullable_receiver_null_reads_nothing_spec_7_5) {
    expectClean(program("",
        "    var e: Encoding? := null;\n"
        "    var total := 0;\n"
        "    for var i in 0 ..< 200 do\n"
        "      using var b := Encoding.UTF8.GetBytes(\"abc\");\n"
        "      var s: string? := e?.GetString(b);\n"
        "      total := total + (s ?? \"\").Length;\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"),
        "0\n");
}

// The result is STORED into a field (the field owns the producer reference)
// and DISCARDED as a bare statement (the producer reference is released at
// once). Both read the same +1 producer as the bound and passed forms.
BEZEL_TEST(encoding_getstring_leak_9831, stored_in_field_and_discarded_spec_28_9) {
    expectClean(
        "module M;\n"
        "import System;\n"
        "import System.Text;\n"
        "public class H\n"
        "  public s: string? := null;\n"
        "end H;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var h := new H();\n"
        "    var enc: Encoding := Encoding.UTF8;\n"
        "    for var i in 0 ..< 200 do\n"
        "      using var b := enc.GetBytes(\"abc\");\n"
        "      h.s := enc.GetString(b);\n"
        "      enc.GetString(b);\n"
        "    end for;\n"
        "    Console.WriteLine(h.s ?? \"none\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n",
        "abc\n");
}
