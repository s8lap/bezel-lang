// Codegen - #9778 / §22.3 + §27.5 + §28.9 (v0.360).
//
// THE ISSUE. A closure local `w` captures another closure local `r`, is
// passed as a `ref` argument, and is then returned by name. #694 frees `r`'s
// capture cell from `w`'s env destructor when `w` is never reassigned, and
// the #9746 fix-forward counts a `ref` argument as a reassignment unless
// `refFormalMayWrite` proves the callee never writes the formal. That proof
// gave up on a GENERIC callee, a RECURSIVE callee, and a DISPATCHED callee
// (an interface member or an abstract method), so a callee that only reads
// its formal leaked the 8-byte cell once per call (1600 B per 200 calls),
// where it was clean before #9746.
//
// THE RULE. §22.3: a `ref` argument is a true alias, so the call may write
// `w` exactly when some body the call can run writes the formal. §27.5: a
// closure is a holder of each captured variable. §28.9: a runtime-managed
// reference is released once, when its last holder lets go, so a `w` the
// call cannot write keeps its initializer lambda and that lambda's cell-free.
//
// `runAotChecked` runs each program under ASan/LSan, and stdout pins the
// values. Every row except the two named controls fails on r30-c1. The
// controls are callees that DO write through `ref` along a path the new
// analysis follows (a recursion cycle, an implementation inherited from a
// base class); each is a heap-use-after-free when that path is not followed.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// `types` declares the callee's types, `statics` adds static members to
// `Program`, and `call` is the statement(s) of `Use` that pass `ref w`, which
// bind `a`. `Use` then reads `r` once more when `readAfter` is set, and
// returns `w`. Main calls `Use` 200 times (n = 0..3 in turn) and sums what
// the returned closures give.
std::string program(const std::string& types, const std::string& statics,
                    const std::string& call, bool readAfter = false) {
    return
        "module M;\n"
        "import System;\n" +
        types +
        "public class Program\n" +
        statics +
        "  public static method Use(n: int): () -> int\n"
        "    var r := lambda() => n + 1;\n"
        "    var w := lambda() => r() + 1;\n" +
        call +
        (readAfter ? "    var x := r() + a;\n" : "") +
        "    return w;\n"
        "  end Use;\n"
        "  public static method Main(): int\n"
        "    var total := 0;\n"
        "    for var j in 0 ..< 200 do\n"
        "      var f := Use(j mod 4);\n"
        "      total := total + f();\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"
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

// LeakSanitizer's byte count (0 when it printed no summary).
unsigned long long leakedBytes(const std::string& text) {
    unsigned long long bytes = 0, allocs = 0;
    if (!bezel::test::aot_detail::parseLeakSummary(text, bytes, allocs))
        return 0ull;
    std::cout << "    [ LEAK COUNT ] " << allocs << " allocation(s) / "
              << bytes << " byte(s) leaked\n";
    return bytes;
}

// No use-after-free, no over-release, the right values, and at most
// `maxLeakBytes` leaked.
void expectNoUseAfterFree(const std::string& src, const std::string& out,
                          unsigned long long maxLeakBytes) {
    JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    BEZEL_EXPECT_TRUE(leakedBytes(text) <= maxLeakBytes);
}

void expectClean(const std::string& src, const std::string& out) {
    JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    BEZEL_EXPECT_EQ(leakedBytes(text), 0ull);
}

// The residue the controls bound: `r`'s 8-byte capture cell, once per call,
// which a `w` the callee really overwrites still leaks (#9741's
// cell-reclamation family). Their read-only twins below run clean.
constexpr unsigned long long kCell = 1600;

// Sum of the returned initializer lambdas: (1+2+3+4)*50 + 200 = 700.
const char* const kReadOnlySum = "700\n";
// Sum when the callee replaced `w` by `lambda() => 9`: 9*200 = 1800.
const char* const kOverwrittenSum = "1800\n";

}  // namespace

// #9778 probe s12: a GENERIC callee whose body only reads its `ref` formal.
// Its direct writes are the same at every instantiation (§14.1), so the
// unsubstituted body decides.
BEZEL_TEST(ref_formal_may_write_precision_9778,
           generic_callee_only_reads_returned_capturer_frees_cell_spec_27_5) {
    expectClean(program("",
        "  public static method X<T>(ref f: () -> int, t: T): int\n"
        "    return f();\n"
        "  end X;\n",
        "    var a := Program.X<int>(ref w, 1);\n"), kReadOnlySum);
}

// #9778 probe s05b: a RECURSIVE callee that passes its formal only to itself
// and otherwise reads it. A cycle adds no write of its own.
BEZEL_TEST(ref_formal_may_write_precision_9778,
           recursive_callee_only_reads_returned_capturer_frees_cell_spec_22_3) {
    expectClean(program("",
        "  public static method X(ref f: () -> int, d: int): int\n"
        "    if d > 0 then\n"
        "      return Program.X(ref f, d - 1);\n"
        "    end if;\n"
        "    return f();\n"
        "  end X;\n",
        "    var a := Program.X(ref w, 3);\n"), kReadOnlySum);
}

// A MUTUALLY recursive pair, neither of which writes the formal.
BEZEL_TEST(ref_formal_may_write_precision_9778,
           mutually_recursive_callees_only_read_returned_capturer_frees_cell_spec_22_3) {
    expectClean(program("",
        "  public static method P(ref f: () -> int, d: int): int\n"
        "    if d > 0 then\n"
        "      return Program.Q(ref f, d - 1);\n"
        "    end if;\n"
        "    return f();\n"
        "  end P;\n"
        "  public static method Q(ref f: () -> int, d: int): int\n"
        "    return Program.P(ref f, d);\n"
        "  end Q;\n",
        "    var a := Program.P(ref w, 3);\n"), kReadOnlySum);
}

// #9778 probe s18: an INTERFACE member whose only implementation in this
// executable reads its formal. An executable has no downstream (§2.8.4
// rule 4), so the implementations are all known.
BEZEL_TEST(ref_formal_may_write_precision_9778,
           interface_member_every_implementation_reads_frees_cell_spec_22_3) {
    expectClean(program(
        "public interface IRef\n"
        "  method W(ref f: () -> int): int;\n"
        "end IRef;\n"
        "public class ImplRef: IRef\n"
        "  public method W(ref f: () -> int): int\n"
        "    return f();\n"
        "  end W;\n"
        "end ImplRef;\n",
        "",
        "    var i: IRef := new ImplRef();\n"
        "    var a := i.W(ref w);\n"), kReadOnlySum);
}

// An ABSTRACT method whose only override reads its formal.
BEZEL_TEST(ref_formal_may_write_precision_9778,
           abstract_method_every_override_reads_frees_cell_spec_22_3) {
    expectClean(program(
        "public abstract class A\n"
        "  public abstract method W(ref f: () -> int): int;\n"
        "end A;\n"
        "public class C: A\n"
        "  public override method W(ref f: () -> int): int\n"
        "    return f();\n"
        "  end W;\n"
        "end C;\n",
        "",
        "    var c: A := new C();\n"
        "    var a := c.W(ref w);\n"), kReadOnlySum);
}

// CONTROL (green on r30-c1): the second of a mutually recursive pair writes
// the formal, so the call writes `w`. Following the cycle must still reach
// that write: a "cycle means no write" answer frees `r`'s cell under the
// frame's later `r()` read (a heap-use-after-free).
BEZEL_TEST(ref_formal_may_write_precision_9778,
           control_mutually_recursive_callee_writes_spec_22_3) {
    expectNoUseAfterFree(program("",
        "  public static method P(ref f: () -> int, d: int): int\n"
        "    if d > 0 then\n"
        "      return Program.Q(ref f, d - 1);\n"
        "    end if;\n"
        "    return f();\n"
        "  end P;\n"
        "  public static method Q(ref f: () -> int, d: int): int\n"
        "    if d = 0 then\n"
        "      f := lambda() => 9;\n"
        "    end if;\n"
        "    return Program.P(ref f, d);\n"
        "  end Q;\n",
        "    var a := Program.P(ref w, 3);\n", /*readAfter=*/true),
        kOverwrittenSum, kCell);
}

// CONTROL (green on r30-c1): the receiver's class implements the interface
// member through a method INHERITED from its base class (§11.2), and that
// method writes the formal, while the other implementation only reads.
// Enumerating only the implementing classes' own members misses the write.
BEZEL_TEST(ref_formal_may_write_precision_9778,
           control_interface_member_inherited_implementation_writes_spec_22_3) {
    expectNoUseAfterFree(program(
        "public interface IRef\n"
        "  method W(ref f: () -> int): int;\n"
        "end IRef;\n"
        "public class B\n"
        "  public method W(ref f: () -> int): int\n"
        "    f := lambda() => 9;\n"
        "    return f();\n"
        "  end W;\n"
        "end B;\n"
        "public class ImplRef: B, IRef\n"
        "end ImplRef;\n"
        "public class ImplR2: IRef\n"
        "  public method W(ref f: () -> int): int\n"
        "    return f();\n"
        "  end W;\n"
        "end ImplR2;\n",
        "",
        "    var i: IRef := new ImplRef();\n"
        "    var a := i.W(ref w);\n", /*readAfter=*/true),
        kOverwrittenSum, kCell);
}
