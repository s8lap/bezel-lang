// Codegen - #9754 / §27.5 + §28.9 (v0.360).
//
// THE ISSUE. A `string` local that a lambda captures, where the lambda may
// outlive the frame (stored in a collection or a field), and that the body then
// returns BY NAME, was freed while the stored env still pointed at it
// (heap-use-after-free). #4198 makes such a capture's envdtor skip its content
// release and lets the `return` hand the frame's one reference to the caller.
// The caller then releases it, and the stored env keeps reading the freed
// value. #9727 fixed the non-escaping twin (every capturer `cellFreeEligible_`)
// and left this shape on the #4198 model.
//
// THE FIX. Such a local (never written, non-nullable, a sync frame) keeps the
// frame's reference in an entry slot of its own, released on every exit of its
// scope. Every env takes a reference of its own at the capture and gives it
// back in its envdtor, and every `return` of the local mints the caller's
// reference. §28.9: "every heap object is disposed exactly once"; §27.5 (a
// captured variable lives as long as the closure that captures it).
//
// `runAotChecked` runs each program under ASan/LSan, so a use-after-free (the
// bug), a double release and a leak all flip the row. Each program calls Mk 200
// times, then calls every stored lambda; stdout pins the total.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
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
    didNotCrash(r, 0, out);
    assertNoLeak(r);
}

}  // namespace

// The issue's repro: the env stored in `fs` outlives Mk, and Mk returns the local. Expected stdout "1100\n".
BEZEL_TEST(string_local_captured_escaping_returned_by_name_9754,
           issue_repro_escaping_capturer_then_return_by_name_spec_27_5) {
    expectClean(
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  public static method Mk(fs: Array<() -> int>, n: int): string\n"
        "    var s := \"abc\" + n.ToString();\n"
        "    fs.Add(lambda() => s.Length);\n"
        "    return s;\n"
        "  end Mk;\n"
        "  public static method Main()\n"
        "    var fs := new Array<() -> int>();\n"
        "    var total := 0;\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      var r := Mk(fs, i);\n"
        "      total := total + r.Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    total := total + fs[0]() + fs[150]();\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n",
        "1100\n");
}

// A return that runs before the capture, and one after it. Expected stdout "1816\n".
BEZEL_TEST(string_local_captured_escaping_returned_by_name_9754,
           early_return_before_the_capture_spec_27_5) {
    expectClean(
        "module M;\n"
        "import System;\n"
        "public class Holder\n"
        "  public F: () -> int;\n"
        "  public constructor()\n"
        "    F := lambda() => 0;\n"
        "  end constructor;\n"
        "end Holder;\n"
        "public class Program\n"
        "  public static method Mk(fs: Array<() -> int>, n: int): string\n"
        "    var s := \"abc\" + n.ToString();\n"
        "    if n mod 3 = 0 then return s; end if;\n"
        "    fs.Add(lambda() => s.Length);\n"
        "    return s;\n"
        "  end Mk;\n"
        "  public static method Main()\n"
        "    var fs := new Array<() -> int>();\n"
        "    var total := 0;\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      var r := Mk(fs, i);\n"
        "      total := total + r.Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    var j := 0;\n"
        "    while j < fs.Count do\n"
        "      total := total + fs[j]();\n"
        "      j := j + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n",
        "1816\n");
}

// The lambda is formed on every other call only. Expected stdout "1635\n".
BEZEL_TEST(string_local_captured_escaping_returned_by_name_9754,
           capture_in_one_branch_spec_27_5) {
    expectClean(
        "module M;\n"
        "import System;\n"
        "public class Holder\n"
        "  public F: () -> int;\n"
        "  public constructor()\n"
        "    F := lambda() => 0;\n"
        "  end constructor;\n"
        "end Holder;\n"
        "public class Program\n"
        "  public static method Mk(fs: Array<() -> int>, n: int): string\n"
        "    var s := \"abc\" + n.ToString();\n"
        "    if n mod 2 = 0 then\n"
        "      fs.Add(lambda() => s.Length);\n"
        "    end if;\n"
        "    return s;\n"
        "  end Mk;\n"
        "  public static method Main()\n"
        "    var fs := new Array<() -> int>();\n"
        "    var total := 0;\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      var r := Mk(fs, i);\n"
        "      total := total + r.Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    var j := 0;\n"
        "    while j < fs.Count do\n"
        "      total := total + fs[j]();\n"
        "      j := j + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n",
        "1635\n");
}

// Two stored envs each need a reference of their own. Expected stdout "3470\n".
BEZEL_TEST(string_local_captured_escaping_returned_by_name_9754,
           two_escaping_capturers_spec_27_5) {
    expectClean(
        "module M;\n"
        "import System;\n"
        "public class Holder\n"
        "  public F: () -> int;\n"
        "  public constructor()\n"
        "    F := lambda() => 0;\n"
        "  end constructor;\n"
        "end Holder;\n"
        "public class Program\n"
        "  public static method Mk(fs: Array<() -> int>, n: int): string\n"
        "    var s := \"abc\" + n.ToString();\n"
        "    fs.Add(lambda() => s.Length);\n"
        "    fs.Add(lambda() => s.Length + 1);\n"
        "    return s;\n"
        "  end Mk;\n"
        "  public static method Main()\n"
        "    var fs := new Array<() -> int>();\n"
        "    var total := 0;\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      var r := Mk(fs, i);\n"
        "      total := total + r.Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    var j := 0;\n"
        "    while j < fs.Count do\n"
        "      total := total + fs[j]();\n"
        "      j := j + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n",
        "3470\n");
}

// The capturer is a class field's value, then stored. Expected stdout "2180\n".
BEZEL_TEST(string_local_captured_escaping_returned_by_name_9754,
           capturer_stored_through_a_field_spec_27_5) {
    expectClean(
        "module M;\n"
        "import System;\n"
        "public class Holder\n"
        "  public F: () -> int;\n"
        "  public constructor()\n"
        "    F := lambda() => 0;\n"
        "  end constructor;\n"
        "end Holder;\n"
        "public class Program\n"
        "  public static method Mk(fs: Array<() -> int>, n: int): string\n"
        "    var s := \"abc\" + n.ToString();\n"
        "    var h := new Holder();\n"
        "    h.F := lambda() => s.Length;\n"
        "    fs.Add(h.F);\n"
        "    return s;\n"
        "  end Mk;\n"
        "  public static method Main()\n"
        "    var fs := new Array<() -> int>();\n"
        "    var total := 0;\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      var r := Mk(fs, i);\n"
        "      total := total + r.Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    var j := 0;\n"
        "    while j < fs.Count do\n"
        "      total := total + fs[j]();\n"
        "      j := j + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n",
        "2180\n");
}

// One capture site runs twice per call: each env takes its own reference. Expected stdout "3270\n".
BEZEL_TEST(string_local_captured_escaping_returned_by_name_9754,
           capture_site_inside_a_loop_spec_27_5) {
    expectClean(
        "module M;\n"
        "import System;\n"
        "public class Holder\n"
        "  public F: () -> int;\n"
        "  public constructor()\n"
        "    F := lambda() => 0;\n"
        "  end constructor;\n"
        "end Holder;\n"
        "public class Program\n"
        "  public static method Mk(fs: Array<() -> int>, n: int): string\n"
        "    var s := \"abc\" + n.ToString();\n"
        "    var k := 0;\n"
        "    while k < 2 do\n"
        "      fs.Add(lambda() => s.Length);\n"
        "      k := k + 1;\n"
        "    end while;\n"
        "    return s;\n"
        "  end Mk;\n"
        "  public static method Main()\n"
        "    var fs := new Array<() -> int>();\n"
        "    var total := 0;\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      var r := Mk(fs, i);\n"
        "      total := total + r.Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    var j := 0;\n"
        "    while j < fs.Count do\n"
        "      total := total + fs[j]();\n"
        "      j := j + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n",
        "3270\n");
}

// A literal initializer: the base model leaked the cell of every call. Expected stdout "1200\n".
BEZEL_TEST(string_local_captured_escaping_returned_by_name_9754,
           literal_initializer_spec_28_9) {
    expectClean(
        "module M;\n"
        "import System;\n"
        "public class Holder\n"
        "  public F: () -> int;\n"
        "  public constructor()\n"
        "    F := lambda() => 0;\n"
        "  end constructor;\n"
        "end Holder;\n"
        "public class Program\n"
        "  public static method Mk(fs: Array<() -> int>, n: int): string\n"
        "    var s := \"lit\";\n"
        "    fs.Add(lambda() => s.Length);\n"
        "    return s;\n"
        "  end Mk;\n"
        "  public static method Main()\n"
        "    var fs := new Array<() -> int>();\n"
        "    var total := 0;\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      var r := Mk(fs, i);\n"
        "      total := total + r.Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    var j := 0;\n"
        "    while j < fs.Count do\n"
        "      total := total + fs[j]();\n"
        "      j := j + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n",
        "1200\n");
}

// The field's capturer is replaced before the return; the stored copy keeps the env. Expected stdout "2180\n".
BEZEL_TEST(string_local_captured_escaping_returned_by_name_9754,
           capturer_field_overwritten_before_the_return_spec_27_5) {
    expectClean(
        "module M;\n"
        "import System;\n"
        "public class Holder\n"
        "  public F: () -> int;\n"
        "  public constructor()\n"
        "    F := lambda() => 0;\n"
        "  end constructor;\n"
        "end Holder;\n"
        "public class Program\n"
        "  public static method Mk(fs: Array<() -> int>, n: int): string\n"
        "    var s := \"abc\" + n.ToString();\n"
        "    var h := new Holder();\n"
        "    h.F := lambda() => s.Length;\n"
        "    fs.Add(h.F);\n"
        "    h.F := lambda() => 1;\n"
        "    return s;\n"
        "  end Mk;\n"
        "  public static method Main()\n"
        "    var fs := new Array<() -> int>();\n"
        "    var total := 0;\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      var r := Mk(fs, i);\n"
        "      total := total + r.Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    var j := 0;\n"
        "    while j < fs.Count do\n"
        "      total := total + fs[j]();\n"
        "      j := j + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n",
        "2180\n");
}

// A path that throws after the capture: the frame's reference is released on the unwind. Expected stdout "51908\n".
BEZEL_TEST(string_local_captured_escaping_returned_by_name_9754,
           throw_after_the_capture_spec_27_5) {
    expectClean(
        "module M;\n"
        "import System;\n"
        "public class Holder\n"
        "  public F: () -> int;\n"
        "  public constructor()\n"
        "    F := lambda() => 0;\n"
        "  end constructor;\n"
        "end Holder;\n"
        "public class Program\n"
        "  public static method Mk(fs: Array<() -> int>, n: int): string\n"
        "    var s := \"abc\" + n.ToString();\n"
        "    fs.Add(lambda() => s.Length);\n"
        "    if n mod 4 = 1 then throw new Exception(\"x\"); end if;\n"
        "    return s;\n"
        "  end Mk;\n"
        "  public static method Main()\n"
        "    var fs := new Array<() -> int>();\n"
        "    var total := 0;\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      try\n"
        "        var r := Mk(fs, i);\n"
        "        total := total + r.Length;\n"
        "      catch var ex: Exception => total := total + 1000;\n"
        "      end;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    var j := 0;\n"
        "    while j < fs.Count do\n"
        "      total := total + fs[j]();\n"
        "      j := j + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n",
        "51908\n");
}

// The local belongs to a lambda body that returns it. Expected stdout "2180\n".
BEZEL_TEST(string_local_captured_escaping_returned_by_name_9754,
           local_of_a_lambda_body_returned_by_name_spec_27_5) {
    expectClean(
        "module M;\n"
        "import System;\n"
        "public class Holder\n"
        "  public F: () -> int;\n"
        "  public constructor()\n"
        "    F := lambda() => 0;\n"
        "  end constructor;\n"
        "end Holder;\n"
        "public class Program\n"
        "  public method Mk(fs: Array<() -> int>, n: int): string\n"
        "    var mk: (int) -> string := lambda(k: int) => do\n"
        "      var s := \"abc\" + k.ToString();\n"
        "      fs.Add(lambda() => s.Length);\n"
        "      return s;\n"
        "    end;\n"
        "    return mk(n);\n"
        "  end Mk;\n"
        "  public static method Main()\n"
        "    var p := new Program();\n"
        "    var fs := new Array<() -> int>();\n"
        "    var total := 0;\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      var r := p.Mk(fs, i);\n"
        "      total := total + r.Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    var j := 0;\n"
        "    while j < fs.Count do\n"
        "      total := total + fs[j]();\n"
        "      j := j + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n",
        "2180\n");
}

// §27.5: each pass's declaration binds a fresh variable; one pass returns its own. Expected stdout "3865\n".
BEZEL_TEST(string_local_captured_escaping_returned_by_name_9754,
           local_declared_in_a_loop_body_returned_from_it_spec_27_5) {
    expectClean(
        "module M;\n"
        "import System;\n"
        "public class Holder\n"
        "  public F: () -> int;\n"
        "  public constructor()\n"
        "    F := lambda() => 0;\n"
        "  end constructor;\n"
        "end Holder;\n"
        "public class Program\n"
        "  public static method Mk(fs: Array<() -> int>, n: int): string\n"
        "    var k := 0;\n"
        "    while k < 3 do\n"
        "      var s := \"abc\" + n.ToString() + k.ToString();\n"
        "      fs.Add(lambda() => s.Length);\n"
        "      if k = n mod 3 then return s; end if;\n"
        "      k := k + 1;\n"
        "    end while;\n"
        "    return \"none\";\n"
        "  end Mk;\n"
        "  public static method Main()\n"
        "    var fs := new Array<() -> int>();\n"
        "    var total := 0;\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      var r := Mk(fs, i);\n"
        "      total := total + r.Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    var j := 0;\n"
        "    while j < fs.Count do\n"
        "      total := total + fs[j]();\n"
        "      j := j + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n",
        "3865\n");
}

// CONTROL (green on the base): #9727's non-escaping shape keeps its own model - no double mint. Expected stdout "1090\n".
BEZEL_TEST(string_local_captured_escaping_returned_by_name_9754,
           control_non_escaping_capturer_9727_shape_spec_27_5) {
    expectClean(
        "module M;\n"
        "import System;\n"
        "public class Holder\n"
        "  public F: () -> int;\n"
        "  public constructor()\n"
        "    F := lambda() => 0;\n"
        "  end constructor;\n"
        "end Holder;\n"
        "public class Program\n"
        "  public static method Mk(fs: Array<() -> int>, n: int): string\n"
        "    var s := \"abc\" + n.ToString();\n"
        "    var f := lambda() => s.Length;\n"
        "    if f() > 100 then return \"big\"; end if;\n"
        "    return s;\n"
        "  end Mk;\n"
        "  public static method Main()\n"
        "    var fs := new Array<() -> int>();\n"
        "    var total := 0;\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      var r := Mk(fs, i);\n"
        "      total := total + r.Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    var j := 0;\n"
        "    while j < fs.Count do\n"
        "      total := total + fs[j]();\n"
        "      j := j + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n",
        "1090\n");
}

// CONTROL (green on the base): the local is not returned, so the envdtor already released it. Expected stdout "1780\n".
BEZEL_TEST(string_local_captured_escaping_returned_by_name_9754,
           control_escaping_capturer_local_not_returned_spec_28_9) {
    expectClean(
        "module M;\n"
        "import System;\n"
        "public class Holder\n"
        "  public F: () -> int;\n"
        "  public constructor()\n"
        "    F := lambda() => 0;\n"
        "  end constructor;\n"
        "end Holder;\n"
        "public class Program\n"
        "  public static method Mk(fs: Array<() -> int>, n: int): string\n"
        "    var s := \"abc\" + n.ToString();\n"
        "    fs.Add(lambda() => s.Length);\n"
        "    return \"q\" + n.ToString();\n"
        "  end Mk;\n"
        "  public static method Main()\n"
        "    var fs := new Array<() -> int>();\n"
        "    var total := 0;\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      var r := Mk(fs, i);\n"
        "      total := total + r.Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    var j := 0;\n"
        "    while j < fs.Count do\n"
        "      total := total + fs[j]();\n"
        "      j := j + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n",
        "1780\n");
}
