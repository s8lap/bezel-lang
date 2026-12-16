// Regression test for issue #10729 — a residual of #10515: a MEMBER CALL on a
// by-value RECORD parameter still kept the caller's reference, so the
// record's string payload was never released at the caller's local's scope
// end, when the member's body called a string METHOD on the receiver's own
// field.
//
// THE DEFECT. The by-value value-shaped argument gate
// (`valueArgToUserCallNonEscaping`, src/codegen/LlvmBackend_Assign.cpp)
// asks the RECEIVER-mode walk (`valueReceiverWalk`) whether the member
// invoked on the argument keeps the argument's payload. Fix #10515 taught
// that walk to read the receiver's own storage the way the parameter mode
// reads the tracked value's storage: a SCALAR field read is a read anywhere,
// a runtime-managed field read is a read only in a string-read position or
// under `.Length`. A BUILT-IN `string` member called ON that field —
// `this.T.IndexOf("1")`, `this.T.Trim()`, `this.T.Substring(0, 1)` — and an
// ITERATION over it — `for var c in this.T` — were in neither position, so
// the walk read the field as a hand-out and the caller's scope-end release
// was never armed.
//
// MEASURED on r30-c1 @ c0a573996 with `bezelc --sanitize=address`, 201
// iterations:
//
//   Direct leak of 6432 byte(s) in 201 object(s) allocated from:
//       #0 ... in main
//   Indirect leak of 895 byte(s) in 201 object(s) allocated from:
//       #0 ... in main
//   SUMMARY: AddressSanitizer: 7327 byte(s) leaked in 402 allocation(s).
//
// 201 x the 32 B string header plus its bytes — one per call.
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
//     of the receiver value, and a bare member read resolving to the receiver
//     IS `this.X` — the two spellings are the same read.
//   * spec §9.6 (v0.361): the `string` surface is COMPILER-PROVIDED, so a
//     built-in string member carries no body to walk and cannot keep the
//     payload beyond the call unless its RESULT carries it.
//
// THE FIX. The receiver-mode walk now reads the receiver's own string field
// in the two positions that cannot carry the payload past the call:
//   * as the RECEIVER of a BUILT-IN `string` member call whose RESULT cannot
//     carry it — a value primitive (`IndexOf`, `Length`, `StartsWith`, …)
//     cannot carry a reference at all, and a `string` result carries it only
//     for a member that MINTS a fresh string (`Trim`, `Substring`, …);
//   * as the ITERATED source of a `for` loop, which reads the code points in
//     place and binds nothing to the string (the loop takes a reference of
//     its own only for a source it owns).
// Everything else stays the conservative ESCAPE — a user member over
// `string` (an extension method), a member whose result carries the payload
// (`ToString`, `AsSpan`, `Split`), a class-typed or nested-record field, a
// stored or returned or captured payload. A bounded leak, never a
// use-after-free.
//
// THE ORACLE. `runAotChecked` — the checked AOT path with the
// AddressSanitizer pass over the GENERATED module and LeakSanitizer at
// exit (`detect_leaks=1:exitcode=99`). A leak therefore changes the exit
// code (99) and the report text, so the row is RED on the base and GREEN
// with the fix. `runAot` pins `detect_leaks=0` and could not see this leak
// at all, so it is not the oracle here (CLAUDE.md, *Test and oracle rules*).
//
// THE ROWS LOOP (201 iterations inside the program), so the leak cannot hide
// under the sanitizer's noise.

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

// The program must run to completion, print `expected`, and report no
// LeakSanitizer / AddressSanitizer finding.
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

// The BOUNDARY CONTROL's oracle: lenient — LeakSanitizer is off (the
// conservative ESCAPE leaks, and that is not pinned here), but the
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

}  // namespace

// THE REGRESSION ROW: the issue's own repro, verbatim.
//
// RED without the fix: 7327 B / 402 allocations leaked over 201 iterations
// (one 32 B string header plus its bytes per call).
//
// The printed sum is 49: the 201 `IndexOf("1")` results (45) plus the length
// of the holder's "init" (4). `IndexOf` returns -1 for a string with no '1'
// ("r0".."r9"), 1 for "r10".."r19", 2 for "r21".."r91" and "r101".."r199"
// (the first '1' in the two- or three-digit part), and -1 elsewhere.
BEZEL_TEST(codegen_byval_record_member_call_10729,
           t_string_method_call_on_the_field_releases_the_payload_at_the_local_scope_end) {
    expectNoLeak(
        "module M; import System;\n"
        "public class Holder\n"
        "  public kept: string;\n"
        "  public owned arr: Array<string>;\n"
        "  public rec: Rec;\n"
        "  public constructor(v: string) this.kept := v; this.arr := new Array<string>(); end constructor;\n"
        "end Holder;\n"
        "public class Util\n"
        "  public static method Echo(s: string): string return s; end Echo;\n"
        "end Util;\n"
        "public record Rec(N: int, T: string)\n"
        "  public method F(): int\n"
        "    return this.T.IndexOf(\"1\");\n"
        "  end F;\n"
        "end Rec;\n"
        "public class Prog\n"
        "  static method Take(e: Rec, h: Holder): int\n"
        "    return e.F();\n"
        "  end Take;\n"
        "  public static method Main()\n"
        "    var total := 0;\n"
        "    var h := new Holder(\"init\");\n"
        "    for var i in 0..200 do\n"
        "      var r := new Rec(i, $\"r{i}\");\n"
        "      total := total + Take(r, h);\n"
        "    end for;\n"
        "    Console.WriteLine(total + h.kept.Length);\n"
        "  end Main;\n"
        "end Prog;\n",
        "49\n");
}

// The FRESH-STRING-RESULT sibling of the row above: `this.T.Trim()` mints a
// NEW string (§9.6), so the member's result is a value of its own and the
// receiver's payload is not carried into it.
//
// RED without the fix: the same 7327 B / 402 allocations.
//
// The printed sum is 694: the lengths of "r0".."r200" (2 x 10 + 3 x 90 +
// 4 x 101 = 20 + 270 + 404).
BEZEL_TEST(codegen_byval_record_member_call_10729,
           t_fresh_string_member_call_on_the_field_releases_the_payload_at_the_local_scope_end) {
    expectNoLeak(
        "module M; import System;\n"
        "public record Rec(N: int, T: string)\n"
        "  public method F(): int\n"
        "    return this.T.Trim().Length;\n"
        "  end F;\n"
        "end Rec;\n"
        "public class Prog\n"
        "  static method Take(e: Rec): int\n"
        "    return e.F();\n"
        "  end Take;\n"
        "  public static method Main()\n"
        "    var total := 0;\n"
        "    for var i in 0..200 do\n"
        "      var r := new Rec(i, $\"r{i}\");\n"
        "      total := total + Take(r);\n"
        "    end for;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Prog;\n",
        "694\n");
}

// The ITERATION sibling: `for var c in this.T` reads the string's code
// points in place and binds nothing to it (the loop variable is a `char`
// value), so the iteration cannot carry the payload past the call.
//
// RED without the fix: the same 7327 B / 402 allocations.
//
// The printed sum is 694 — the number of code points, as above.
BEZEL_TEST(codegen_byval_record_member_call_10729,
           t_string_iteration_over_the_field_releases_the_payload_at_the_local_scope_end) {
    expectNoLeak(
        "module M; import System;\n"
        "public record Rec(N: int, T: string)\n"
        "  public method F(): int\n"
        "    var n := 0;\n"
        "    for var c in this.T do\n"
        "      n := n + 1;\n"
        "    end for;\n"
        "    return n;\n"
        "  end F;\n"
        "end Rec;\n"
        "public class Prog\n"
        "  static method Take(e: Rec): int\n"
        "    return e.F();\n"
        "  end Take;\n"
        "  public static method Main()\n"
        "    var total := 0;\n"
        "    for var i in 0..200 do\n"
        "      var r := new Rec(i, $\"r{i}\");\n"
        "      total := total + Take(r);\n"
        "    end for;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Prog;\n",
        "694\n");
}

// THE BOUNDARY CONTROL: the callee COPIES the receiver's payload into a
// record and parks that record in a class field. The copy is §9.7's RAW
// aggregate copy — it mints no reference of its own — so the parked record
// SHARES the caller's +1 and the caller's own scope-end release must stay
// unarmed; the row reads the parked copy AFTER the caller's scope has ended,
// so arming that release would free the string under it.
//
// It is green on the base (the base leaks) and stays green with the fix (the
// conservative ESCAPE leaks, which the lenient oracle tolerates). It is RED
// under the plausible wrong fix "treat every string read of the receiver as a
// read" — the callee's copy is then a read, the caller's release is armed,
// and the parked record dangles (MEASURED: heap-use-after-free).
//
// The printed sum is 200 (the loop's 200 iterations of 1) + 4 (the length
// of the last parked payload "r199") = 204.
BEZEL_TEST(codegen_byval_record_member_call_10729,
           t_the_payload_copied_into_a_parked_record_is_not_a_use_after_free) {
    expectNoUseAfterFree(
        "module M; import System;\n"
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
        "end Rec;\n"
        "public class Prog\n"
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
        "end Prog;\n",
        "204\n");
}
