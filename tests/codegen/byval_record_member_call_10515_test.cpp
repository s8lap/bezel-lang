// Regression test for issue #10515 — a MEMBER CALL on a by-value RECORD
// parameter kept the caller's reference, so the record's string payload was
// never released at the caller's local's scope end.
//
// THE DEFECT. The by-value value-shaped argument gate
// (`valueArgToUserCallNonEscaping`, src/codegen/LlvmBackend_Assign.cpp)
// asks the RECEIVER-mode walk (`valueReceiverWalk`) whether the member
// invoked on the argument keeps the argument's payload. That walk answered
// "escapes" for a member whose body only READS a runtime-managed field of
// the receiver — `this.T.Length` — so the caller's record local was read as
// an ESCAPE by the record-call-result walk (`StringEscapeWalker::walkCallArgs`,
// src/codegen/LlvmBackend_Setup.cpp) and its scope-end release
// (`recordStringFields`) was never armed. MEASURED on r30-c1 @ cadc82e82
// with `bezelc --sanitize=address`, 201 iterations:
//
//   Direct leak of 6432 byte(s) in 201 object(s) allocated from:
//       #0 ... in main
//   Indirect leak of 895 byte(s) in 201 object(s) allocated from:
//       #0 ... in main
//   SUMMARY: AddressSanitizer: 7327 byte(s) leaked in 402 allocation(s).
//
// 201 x the 32 B string header plus its bytes — one per call.
//
// THE SPELLING INDEPENDENCE. The same shape in the GENERIC spelling — a
// formal declared at the callee's own type parameter, bound at the call to a
// record — leaked identically: there the member call `e.Get("x")` resolves to
// the INTERFACE's method (§12.1: a member declared on an interface is
// dispatched, so its body is not the declared one), and the receiver walk
// could not read it.
//
// WHAT THE DOCUMENTS REQUIRE.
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
//   * spec §14.1 (v0.361): an instantiation of a generic declaration is "the
//     constructed type or constructed member obtained by substituting type
//     arguments for its type parameters", and §9.6: a record is implicitly
//     SEALED and admits no dispatch modifier — so at the instantiation the
//     member call reaches the substituted type's own member.
//
// THE FIX. The receiver-mode walk now reads the receiver's own storage the
// way the parameter mode reads the tracked value's storage: a SCALAR field
// read is a read anywhere, a runtime-managed field read is a read only in a
// string-read position or under `.Length`, and everything else — a computed
// property, a class-typed field, a stored or returned or captured payload —
// stays the conservative ESCAPE (a bounded leak, never a use-after-free).
// The EXPLICIT spelling `this.F` and the BARE `F` are the same read, so they
// answer alike. At an instantiation of a generic callee the member call
// reaches the SUBSTITUTED type's own member (§14.1), whose body is visible.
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

// THE REGRESSION ROW: the issue's own repro, verbatim in shape.
//
// RED without the fix: 7327 B / 402 allocations leaked over 201 iterations
// (one 32 B string header plus its bytes per call). The admitting twin (the
// callee that reads nothing) is clean on the base, and the discriminator is
// exactly the member READ.
//
// `0..200` is the INCLUSIVE range, so the program runs 201 iterations and
// prints the sum of the 201 string lengths: "r0".."r9" are 2 (20), "r10"..
// "r99" are 3 (270), "r100".."r200" are 4 (404) — 694.
BEZEL_TEST(codegen_byval_record_member_call_10515,
           t_member_read_releases_the_payload_at_the_local_scope_end) {
    expectNoLeak(
        "module M; import System;\n"
        "public record Rec(N: int, T: string)\n"
        "  public method Len(): int\n"
        "    return this.T.Length;\n"
        "  end Len;\n"
        "end Rec;\n"
        "public class Prog\n"
        "  static method Take(e: Rec): int\n"
        "    return e.Len();\n"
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

// THE GENERIC SPELLING of the same shape — the issue's second repro. The
// formal is declared at the callee's own type parameter and bound AT THIS
// CALL to a record, so §14.1 makes it an ordinary by-value record parameter
// of the instantiation. The member call `e.Get("x")` resolves to the
// INTERFACE's method (§12.1), whose body the receiver walk could not read;
// at the instantiation the call reaches the record's own `Get` (§14.1,
// §9.6's sealed records), whose body IS visible.
//
// RED without the fix: the same 7327 B / 402 allocations.
//
// The printed sum is 201 + 694 = 895: `e.Get("x")` is "x" + the record's
// string, so each iteration adds 1 for the "x" and the string's length.
BEZEL_TEST(codegen_byval_record_member_call_10515,
           t_generic_member_read_releases_the_payload_at_the_local_scope_end) {
    expectNoLeak(
        "module M; import System;\n"
        "public interface IA\n"
        "  method Get(s: string): string;\n"
        "end IA;\n"
        "public record Rec(N: int, T: string): IA\n"
        "  public method Get(s: string): string\n"
        "    return s + this.T;\n"
        "  end Get;\n"
        "end Rec;\n"
        "public class Prog\n"
        "  static method Take<T>(e: T): int where T: IA\n"
        "    return e.Get(\"x\").Length;\n"
        "  end Take;\n"
        "  public static method Main()\n"
        "    var total := 0;\n"
        "    for var i in 0..200 do\n"
        "      var r := new Rec(i, $\"r{i}\");\n"
        "      total := total + Take<Rec>(r);\n"
        "    end for;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Prog;\n",
        "895\n");
}

// THE FIRST BOUNDARY CONTROL: the record HELD AFTER THE CALL. The caller
// reads the record's payload after the member call returns, so the payload
// must still be alive then.
//
// It is green on the base (the base's blanket refusal leaks, which the
// lenient oracle tolerates) and stays green with the fix. It is RED under
// the plausible wrong fix "release the record local at the call site" —
// which frees the string under the caller and makes the read after the call
// a heap-use-after-free.
//
// The printed sum is 2 x 694 = 1388: the member call's result and the read
// after it.
BEZEL_TEST(codegen_byval_record_member_call_10515,
           t_record_held_after_the_call_is_not_a_use_after_free) {
    expectNoUseAfterFree(
        "module M; import System;\n"
        "public record Rec(N: int, T: string)\n"
        "  public method Len(): int\n"
        "    return this.T.Length;\n"
        "  end Len;\n"
        "end Rec;\n"
        "public class Prog\n"
        "  static method Take(e: Rec): int\n"
        "    return e.Len();\n"
        "  end Take;\n"
        "  public static method Main()\n"
        "    var total := 0;\n"
        "    for var i in 0..200 do\n"
        "      var r := new Rec(i, $\"r{i}\");\n"
        "      total := total + Take(r) + r.T.Length;\n"
        "    end for;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Prog;\n",
        "1388\n");
}

// THE SECOND BOUNDARY CONTROL: the callee STORES the payload, so the
// conservative ESCAPE must stand. The stored copy ALIASES the caller's +1
// (§9.7's raw aggregate copy — a field store of a by-value parameter mints
// no reference of its own), so the caller's own release must stay unarmed;
// the row reads the STORED record's payload AFTER the caller's scope has
// ended, so arming that release would free the string under the holder.
//
// It is green on the base (the base leaks) and stays green with the fix
// (the conservative ESCAPE leaks, which the lenient oracle tolerates). It
// is RED under the plausible wrong fix "arm the caller's release for every
// member call" — the freed string dangles under the holder.
//
// The printed sum is 200 (the loop's 200 iterations of 1) + 4 (the length
// of the last stored payload "r199") = 204.
BEZEL_TEST(codegen_byval_record_member_call_10515,
           t_payload_stored_by_the_callee_is_not_a_use_after_free) {
    expectNoUseAfterFree(
        "module M; import System;\n"
        "public record Rec(N: int, T: string)\n"
        "  public method Len(): int\n"
        "    return this.T.Length;\n"
        "  end Len;\n"
        "end Rec;\n"
        "public class Holder\n"
        "  public kept: Rec;\n"
        "  public constructor(v: Rec) this.kept := v; end constructor;\n"
        "end Holder;\n"
        "public class Prog\n"
        "  static method Take(e: Rec, h: Holder): int\n"
        "    h.kept := e;\n"
        "    return 1;\n"
        "  end Take;\n"
        "  static method Read(h: Holder): int\n"
        "    return h.kept.T.Length;\n"
        "  end Read;\n"
        "  public static method Main()\n"
        "    var h := new Holder(new Rec(-1, \"init\"));\n"
        "    var total := 0;\n"
        "    for var i in 0..199 do\n"
        "      var r := new Rec(i, $\"r{i}\");\n"
        "      total := total + Take(r, h);\n"
        "    end for;\n"
        "    total := total + Read(h);\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Prog;\n",
        "204\n");
}
