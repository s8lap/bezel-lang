// Regression test for issue #10730 — a residual of #10515: a member call on a
// by-value RECORD parameter of an IMPORTED record type still kept the
// caller's reference, so the record's string payload was never released at
// the caller's local's scope end.
//
// THE DEFECT. The by-value value-shaped argument gate
// (`valueArgToUserCallNonEscaping`, src/codegen/LlvmBackend_Assign.cpp)
// asks the RECEIVER-mode walk (`valueReceiverWalk`) whether the member
// invoked on the argument keeps the argument's payload. That walk reads the
// member's BODY — and for a member of an IMPORTED record type the body is
// not visible to the importing compilation, so the walk could not answer and
// every such member read "escapes": the caller's scope-end release was never
// armed and the payload leaked for ever.
//
// MEASURED on r30-c1 @ c0a573996 with `bezelc --sanitize=address`, 201
// iterations (the library compiled with `-c`, the app with `--import`):
//
//   Direct leak of 6432 byte(s) in 201 object(s) allocated from:
//       #0 ... in main
//   Indirect leak of 895 byte(s) in 201 object(s) allocated from:
//       #0 ... in main
//   SUMMARY: AddressSanitizer: 7327 byte(s) leaked in 402 allocation(s).
//
// THE DOCUMENTS REQUIRE.
//   * spec §28.3 (v0.361): a PLAIN parameter is a borrow SOURCE — the
//     caller's own reference survives the call.
//   * spec §28.9 (v0.361): a runtime-managed value is released exactly once,
//     by the scope that owns it — here the caller's local, at its scope end.
//   * spec §9.7 (v0.361): a record's by-value copy is a RAW aggregate copy —
//     it mints no reference of its own, so the callee's copy SHARES the
//     caller's +1 and the caller keeps the obligation.
//   * spec §9 (v0.361) *Value receivers are borrows*: `this` binds a BORROW
//     of the receiver value, so a member that only READS the receiver's
//     fields leaves no unowned alias of the payload behind.
//   * spec §14.1 (v0.361) + §9.6 (v0.361): at an instantiation of a generic
//     callee the member call reaches the SUBSTITUTED type's own member —
//     and a record is implicitly SEALED, so that member is the one the call
//     reaches, not a vtable slot.
//   * spec §2.5 / §2.6 (v0.361) *Module metadata*: a module's public
//     interface travels with its artifact, so the facts an importer cannot
//     work out for itself are carried in the metadata.
//
// THE FIX. The exporter computes the member's own RECEIVER verdict — the
// very analysis the local path asks (`Emitter::isCalleeValueReceiverNonEscaping`)
// — while its bodies are visible, and ships it in the module metadata (a
// 23rd trailing scalar of the member record, §2.5 / §2.6: no schema bump; an
// older blob reads the missing bit as "escapes", the conservative direction
// an old dependency already exhibits). The importer reads it back and
// answers the member call the same way the local path does.
//
// The callee that STORES the payload keeps the conservative ESCAPE: the
// library records "escapes" for it, so the importer's caller keeps its +1.
//
// THE ORACLE. `runAotModulesChecked` — a real `-c` library object and an
// `--import` app, built under ASan/LSan with checked contracts. The
// BOUNDARY CONTROL uses `runAotModules` with the AddressSanitizer on and
// LeakSanitizer off: the conservative ESCAPE leaks (which that row does not
// pin), but a use-after-free aborts the program, so the exit code and the
// stdout both change.
//
// THE ROWS LOOP (201 iterations inside the program), so the leak cannot hide
// under the sanitizer's noise.

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>
#include <vector>

using bezel::test::JitResult;
using bezel::test::ModuleSource;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes (LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0).
void assertNoLeak(const JitResult& r) {
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

// The program compiled, linked and ran to completion with the exact output,
// and neither AddressSanitizer nor the §28.9 over-release check fired.
void ranWith(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// The importing app: 201 iterations, each building a record local that owns a
// fresh string (so a missed release is a real heap allocation) and passing it
// BY VALUE to a local callee that calls a member on it. `prelude` is the
// callee, declared inside the app's class.
std::string app(const std::string& prelude, const std::string& call) {
    return "module App; import System; import Lib;\n"
           "public class Program\n" + prelude +
           "  public static method Main()\n"
           "    var total := 0;\n"
           "    for var i in 0..200 do\n"
           "      var r := new Rec(i, $\"r{i}\");\n"
           "      total := total + (" + call + ");\n"
           "    end for;\n"
           "    Console.WriteLine(total);\n"
           "  end Main;\n"
           "end Program;\n";
}

}  // namespace

// ROW 1 — THE ISSUE'S REPRO: the CALLEE is local and the RECORD TYPE is
// imported, so the callee's body calls a member whose body the importer
// cannot see. The library's recorded verdict says the member only READS the
// receiver's payload, so the app releases `r` at its scope end (§28.9).
//
// RED without the fix: the app leaks 7327 B / 402 allocations over the 201
// iterations.
//
// The printed sum is 694 — the lengths of "r0".."r200" (2 x 10 + 3 x 90 +
// 4 x 101 = 20 + 270 + 404).
BEZEL_TEST(imported_byval_record_member_call_10730,
           imported_record_member_read_releases_the_payload_spec_28_9) {
    std::vector<ModuleSource> mods;
    mods.push_back({"Lib",
                    "module Lib; import System;\n"
                    "public record Rec(N: int, T: string)\n"
                    "  public method Len(): int\n"
                    "    return this.T.Length;\n"
                    "  end Len;\n"
                    "end Rec;\n"});
    mods.push_back({"App", app("  static method Take(e: Rec): int\n"
                               "    return e.Len();\n"
                               "  end Take;\n",
                               "Take(r)")});
    JitResult r = bezel::test::runAotModulesChecked(std::move(mods), "App");
    ranWith(r, "694\n");
    assertNoLeak(r);
}

// ROW 2 — the GENERIC spelling of the same shape: the callee's formal is
// declared at the callee's own type parameter, bound at the call to the
// imported record, so §14.1 makes it an ordinary by-value record parameter
// of the instantiation. The member call `e.Get("x")` resolves to the
// IMPORTED INTERFACE's method (§12.1) — and at the instantiation it reaches
// the imported record's own `Get` (§9.6's sealed records), whose body the
// importer still cannot see.
//
// RED without the fix: the app leaks 7327 B / 402 allocations over the 201
// iterations.
//
// The printed sum is 895: `e.Get("x")` is "x" + the record's string, so each
// iteration adds 1 for the "x" and the string's length.
BEZEL_TEST(imported_byval_record_member_call_10730,
           imported_record_generic_member_read_releases_the_payload_spec_28_9) {
    std::vector<ModuleSource> mods;
    mods.push_back({"Lib",
                    "module Lib; import System;\n"
                    "public interface IA\n"
                    "  method Get(s: string): string;\n"
                    "end IA;\n"
                    "public record Rec(N: int, T: string): IA\n"
                    "  public method Get(s: string): string\n"
                    "    return s + this.T;\n"
                    "  end Get;\n"
                    "end Rec;\n"});
    mods.push_back({"App",
                    "module App; import System; import Lib;\n"
                    "public class Program\n"
                    "  static method TakeG<T>(e: T): int where T: IA\n"
                    "    return e.Get(\"x\").Length;\n"
                    "  end TakeG;\n"
                    "  public static method Main()\n"
                    "    var total := 0;\n"
                    "    for var i in 0..200 do\n"
                    "      var r := new Rec(i, $\"r{i}\");\n"
                    "      total := total + TakeG<Rec>(r);\n"
                    "    end for;\n"
                    "    Console.WriteLine(total);\n"
                    "  end Main;\n"
                    "end Program;\n"});
    JitResult r = bezel::test::runAotModulesChecked(std::move(mods), "App");
    ranWith(r, "895\n");
    assertNoLeak(r);
}

// THE BOUNDARY CONTROL: the imported member COPIES the receiver's payload
// into a record and parks that record in a class field. The copy is §9.7's
// RAW aggregate copy — it mints no reference of its own — so the parked
// record SHARES the caller's +1 and the caller's own scope-end release must
// stay unarmed; the row reads the parked copy AFTER the caller's scope has
// ended, so arming that release would free the string under it.
//
// It is green on the base (the base leaks) and stays green with the fix (the
// conservative ESCAPE leaks, which the lenient oracle tolerates). It is RED
// under the plausible wrong fix "release the argument of every imported
// member call" — the library's recorded verdict is ignored, the release is
// armed, and the parked record dangles (MEASURED: heap-use-after-free).
//
// The printed sum is 200 (the loop's 200 iterations of 1) + 4 (the length
// of the last parked payload "r199") = 204.
BEZEL_TEST(imported_byval_record_member_call_10730,
           imported_member_that_parks_a_copy_of_the_payload_is_not_a_use_after_free) {
    std::vector<ModuleSource> mods;
    mods.push_back({"Lib",
                    "module Lib; import System;\n"
                    "public record Inner(T: string)\n"
                    "end Inner;\n"
                    "public class Box\n"
                    "  public inner: Inner;\n"
                    "  public constructor(i: Inner) this.inner := i; end constructor;\n"
                    "end Box;\n"
                    "public record Rec(N: int, T: string)\n"
                    "  public method F(b: Box): int\n"
                    "    b.inner := new Inner(this.T);\n"
                    "    return 1;\n"
                    "  end F;\n"
                    "end Rec;\n"});
    mods.push_back({"App",
                    "module App; import System; import Lib;\n"
                    "public class Program\n"
                    "  static method Take(e: Rec, b: Box): int\n"
                    "    return e.F(b);\n"
                    "  end Take;\n"
                    "  public static method Main()\n"
                    "    var b := new Box(new Inner(\"init\"));\n"
                    "    var total := 0;\n"
                    "    for var i in 0..199 do\n"
                    "      var r := new Rec(i, $\"r{i}\");\n"
                    "      total := total + Take(r, b);\n"
                    "    end for;\n"
                    "    Console.WriteLine(total + b.inner.T.Length);\n"
                    "  end Main;\n"
                    "end Program;\n"});
    bezel::codegen::CodegenOptions opts;
    opts.sanitizeAddress = true;   // a use-after-free aborts the program
    JitResult r = bezel::test::runAotModules(mods, "App", opts);
    ranWith(r, "204\n");
}
