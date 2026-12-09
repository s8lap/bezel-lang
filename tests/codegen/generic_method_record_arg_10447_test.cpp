// Regression test for issue #10447 — a GENERIC method's by-value parameter,
// substituted with a RECORD that holds a `string`, retained the record's
// payload and never released it: the caller's record local's scope-end
// release was never armed, so one string leaked per call.
//
// THE DEFECT. `valueArgToUserCallNonEscaping`
// (src/codegen/LlvmBackend_Assign.cpp) refused EVERY generic callee
// outright, so the caller's record local was read as an ESCAPE by the
// record-call-result walk (`StringEscapeWalker::walkCallArgs`,
// src/codegen/LlvmBackend_Setup.cpp) and its scope-end release
// (`recordStringFields`) never armed. MEASURED on r30-c1 @ acaeb28c3 with
// `bezelc --sanitize=address`, 201 iterations:
//
//   Direct leak of 6432 byte(s) in 201 object(s) allocated from:
//       #0 ... in main
//   Indirect leak of 895 byte(s) in 201 object(s) allocated from:
//       #0 ... in main
//   SUMMARY: AddressSanitizer: 7327 byte(s) leaked in 402 allocation(s).
//
// 201 x the 32 B string header plus its bytes — one per call.
//
// WHAT THE DOCUMENTS REQUIRE.
//   * spec §14.1 (v0.361) *Instantiation and its site*: an instantiation of
//     a generic declaration is "the constructed type or constructed member
//     obtained by substituting type arguments for its type parameters" — so
//     the specialised member is an ORDINARY member, and a `T` formal bound
//     to a record at this call is an ordinary by-value record parameter
//     there. The argument accounting of the generic call path must match the
//     non-generic twin's.
//   * spec §9.7 (v0.361): a record's by-value copy is a RAW aggregate copy —
//     it mints no reference of its own, so the callee's copy SHARES the
//     caller's +1 and the caller keeps the obligation.
//   * spec §28.3 (v0.361): a PLAIN parameter is a borrow SOURCE — the
//     caller's own reference survives the call.
//   * spec §28.9 (v0.361): a runtime-managed value is released exactly once,
//     by the scope that owns it — here the caller's local, at its scope end.
//
// THE FIX. The by-value argument gate now answers a generic callee whose
// formal is declared at one of the callee's OWN type parameters and bound at
// THIS call to a RECORD: the callee's copy is §9.7's raw aggregate copy, so
// the caller's own reference survives the call, and the caller's scope-end
// release is armed exactly when the callee provably keeps NOTHING of the
// formal (the callee-side body walk, run for that instantiation). Every
// other generic signature keeps the conservative ESCAPE (a leak, never a
// use-after-free).
//
// THE ORACLE. `runAotChecked` — the checked AOT path with the
// AddressSanitizer pass over the GENERATED module and LeakSanitizer at
// exit (`detect_leaks=1:exitcode=99`). A leak therefore changes the exit
// code (99) and the report text, so the row is RED on the base and GREEN
// with the fix. `runAot` pins `detect_leaks=0` and could not see this leak
// at all, so it is not the oracle here (CLAUDE.md, *Test and oracle rules*).
//
// THE ROW LOOPS (201 iterations inside the program), so the leak cannot hide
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
// (one 32 B string header plus its bytes per call). The non-generic twin
// (`Take(e: Rec): int`) is clean on the base, and §14.1 makes the two the
// same method — the generic spelling must not change the ownership.
//
// `0..200` is the INCLUSIVE range, so the program runs 201 iterations and
// prints the sum of 201 ones.
BEZEL_TEST(codegen_generic_method_record_arg_10447,
           t_formal_record_arg_releases_its_string_at_the_local_scope_end) {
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
        "    return 1;\n"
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
        "201\n");
}

// THE BOUNDARY CONTROL: the shape that must never become a use-after-free.
// A generic callee that STORES its `T` formal into a longer-lived slot
// keeps the record's payload, so the caller's own release must stay
// unarmed — the conservative ESCAPE, which leaks. The row READS the stored
// record's string field AFTER the call, so the plausible wrong fix "release
// every T-formal record argument" (which frees the string under the slot)
// turns this row RED with a heap-use-after-free.
//
// It is green on the base (the base's blanket refusal leaks) and stays
// green with the fix — the fix keeps the ESCAPE for a callee that STORES
// the formal.
//
// THE FIXTURE. `Holder<T>` declares a non-nullable field `kept`, so §7.9
// (v0.361) requires an initialiser or a constructor that assigns it: since
// #10182 the class-without-a-constructor spelling is REJECTED ("non-nullable
// field `kept` needs an initializer or a constructor that assigns it
// (§7.9)"), so the control row needs a constructor and a construction that
// passes one. The shape is unchanged by that — the constructor assigns the
// field exactly as `Put` does, and the first `Put` overwrites the initial
// value before the row reads it.
BEZEL_TEST(codegen_generic_method_record_arg_10447,
           t_formal_record_arg_stored_by_the_callee_is_not_a_use_after_free) {
    expectNoUseAfterFree(
        "module M; import System;\n"
        "public interface IA\n"
        "  method Get(s: string): string;\n"
        "end IA;\n"
        "public record Rec(N: int, T: string): IA\n"
        "  public method Get(s: string): string\n"
        "    return s + this.T;\n"
        "  end Get;\n"
        "end Rec;\n"
        "public class Holder<T>\n"
        "  public kept: T;\n"
        "  public constructor(v: T) this.kept := v; end constructor;\n"
        "  public method Put(v: T)\n"
        "    this.kept := v;\n"
        "  end Put;\n"
        "end Holder;\n"
        "public class Prog\n"
        "  static method Take<T>(e: T, h: Holder<T>): int where T: IA\n"
        "    h.Put(e);\n"
        "    return 1;\n"
        "  end Take;\n"
        "  public static method Main()\n"
        "    var total := 0;\n"
        "    var h := new Holder<Rec>(new Rec(-1, \"init\"));\n"
        "    for var i in 0..200 do\n"
        "      var r := new Rec(i, $\"r{i}\");\n"
        "      total := total + Take<Rec>(r, h) + h.kept.T.Length;\n"
        "    end for;\n"
        "    total := total + h.kept.T.Length;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Prog;\n",
        // 201 iterations, each adding the callee's 1 and the length of the
        // stored record's string field ("r0" .. "r200": 2 for 0-9, 3 for
        // 10-99, 4 for 100-200) — 201 + 694.
        "899\n");
}
