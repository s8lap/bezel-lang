// Spec-derived regression tests for issue #10138 — the SELECTOR form of
// `Min()` / `Max()` whose selector's RESULT TYPE is NULLABLE (`string?`) is
// ADMITTED by sema and reaches CODEGEN, which emits malformed IR and aborts
// the compiler with an LLVM IR verification failure, instead of being refused
// at the call (stdlib §5, spec §14.2, v0.363).
//
// THE RULE. stdlib §5 declares the selector form as
//     public method Min<U>(selector: (T) -> U): U where U: IComparable<U>;
//     public method Max<U>(selector: (T) -> U): U where U: IComparable<U>;
// so `U` is the SELECTOR'S RETURN TYPE, and spec §14.2 (v0.363) reads a bound
// naming an interface as admitting "only non-nullable substitutions":
//
//     "A type-bound constraint — naming a class or interface — implies
//      non-null T. A nullable type `MyClass?` or `IFoo?` is distinct from its
//      non-nullable form (§7.1) and a `null` value satisfies no interface
//      contract, so a class or interface bound admits only non-nullable
//      substitutions, as `where T: class` does; inside the generic body, T
//      is non-nullable and `T?` is its nullable companion."
//
// `IComparable<U>` names an interface, so `U = string?` cannot satisfy the
// bound: a `null` projection has no place in an order, and the documents
// define no order over nulls. spec §14.2 *Conditions* (v0.363) then reads
// the call as "not a call at a non-satisfying instantiation", so the
// compiler must REFUSE it.
//
// THE SIBLINGS AGREE, and they are the measure of this fix:
//   * the NO-SELECTOR family refuses a nullable ELEMENT for exactly this
//     reason (#9537's enum, #9544's record / class — the same phrase, "a
//     class or interface bound admits only non-nullable substitutions
//     (spec §14.2)");
//   * the `Sum` / `Average` SELECTOR gates refuse a nullable `U` for their
//     own bounds (#8690 — "`int?` is nullable").
// The `Min` / `Max` selector gate was the only one of the three that left a
// nullable `U` undecided.
//
// `U` is the PROJECTION, not the element: the conformance corpus case
// `l5_1_9912` pins that "the selector overload bounds U (the projected int),
// not T" — a NULLABLE ELEMENT with a non-nullable projection stays admitted.
// The last row below pins that here too.
//
// WHAT WAS BROKEN. MEASURED on the base (r30-c1 @ 1e59c7dd7), a nullable
// `U` fell through to CODEGEN's numeric path, whose accumulator is the `int`
// PLACEHOLDER: the closure was called through an `i32` signature while it
// returned a pointer, and the call's result was an `i32` where sema typed
// `string?`. The issue's own repro ended in an LLVM IR verification failure
// —
//     GEP base pointer is not a vector or a vector of pointers
//       %169 = getelementptr inbounds nuw %bz.string, i32 %168, 0, 1
//     Load operand must be a pointer.
//       %str.len251 = load i64, i32 %169, align 8
//     bezelc: codegen error: IR verification failed
// — and the nullable projections of #8107 SEGFAULTED the compiler instead
// (`Emitter::nullablePrimHasValue`, exit 139) when the result was CONSUMED
// as a nullable (`r = null` / `r!.ToString()`). Both are the SAME defect:
// the call reached a lowering that has no shape for a nullable `U`.
//
// The rows are on the AOT oracle (the real driver), not the deprecated
// in-process JIT harness.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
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

int lineOf(const std::string& src, const std::string& needle) {
    const auto pos = src.find(needle);
    if (pos == std::string::npos) return -1;
    int line = 1;
    for (std::size_t i = 0; i < pos; ++i)
        if (src[i] == '\n') ++line;
    return line;
}

// The driver's captured stderr is ONE blob (every `<path>:<line>:<col>: `
// line of a rejected compile lands in a single `Diagnostic`), so the LINE a
// diagnostic was reported at is read out of that text. This asks the precise
// question: is there a diagnostic ON LINE `line` whose text contains
// `needle`? — the call's line, and the specific diagnostic.
bool reportsAtLine(const JitResult& r, int line, const char* needle) {
    const std::string prefix = ":" + std::to_string(line) + ":";
    const std::string want(needle);
    for (const auto& d : r.diagnostics.diagnostics()) {
        std::size_t pos = 0;
        while ((pos = d.message.find(prefix, pos)) != std::string::npos) {
            const std::size_t end = d.message.find('\n', pos);
            const std::string text =
                d.message.substr(pos, end == std::string::npos
                                          ? std::string::npos
                                          : end - pos);
            if (text.find(want) != std::string::npos) return true;
            pos += prefix.size();
        }
    }
    return false;
}

// The shared assertion: the call is REFUSED at its own line, with the §14.2
// wording, and the compiler did NOT end in the base's two failures — the
// LLVM IR verification abort (the `string?` shapes) and the compiler CRASH
// (`Emitter::nullablePrimHasValue`, exit 139 — the `int?` / `Guid?` /
// record shapes). A crash reaches this helper as an Error diagnostic too
// ("runAot: compiler CRASHED (signal 11)"), so `hasErrors()` alone cannot
// tell the two apart: the CRASHED literal is excluded explicitly.
void expectRefusedAtCall(const JitResult& r, const std::string& src,
                         const std::string& callText, const char* method,
                         const std::string& spelling) {
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    const int line = lineOf(src, callText);
    BEZEL_EXPECT_TRUE(line > 0);
    BEZEL_EXPECT_TRUE(reportsAtLine(
        r, line,
        (std::string(method) +
         "(selector) requires the selector's result type to satisfy "
         "`U: IComparable<U>`"
         " (stdlib §5 / spec §14.2 / #9471 / #10138)")
            .c_str()));
    BEZEL_EXPECT_TRUE(reportsAtLine(
        r, line,
        ("`" + spelling + "` does not conform to `IComparable<" + spelling +
         ">`")
            .c_str()));
    BEZEL_EXPECT_TRUE(reportsAtLine(
        r, line,
        "a class or interface bound admits only non-nullable substitutions "
        "(spec §14.2)"));
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("IR verification failed") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("compiler CRASHED") ==
                      std::string::npos);
}

// The issue's own repro, VERBATIM from #10138 — a `string?` MINTING
// projection (`s + "!"`), the shape the #7170 / #7215 ruling admitted (the
// sema minting gate was lifted for the fresh-string forms).
const char* kIssueMint =
    "module M;\n"
    "import System.Collections.Linq;\n"
    "public class P\n"
    "  public static method Bang(s: string): string => s + \"!\";\n"
    "\n"
    "  public static method Once(k: int): int\n"
    "    using var xs: Array<int> := [3, 1, 22];\n"
    "    using var ws: Array<string> := [\"a\" + k.ToString(), \"bb\" + "
    "k.ToString(), \"a\" + k.ToString(), \"ccc\"];\n"
    "    var t: int := 0;\n"
    "    var m := ws.Max(lambda(s) => (if s.Length > 2 then s + \"!\" else "
    "null));\n"
    "    if m <> null then t := m.Length; end if;\n"
    "    return t;\n"
    "  end Once;\n"
    "  public static method Main(): int\n"
    "    var r: int := 0;\n"
    "    for var k in 1 .. 200 do r := Once(k); end for;\n"
    "    Console.WriteLine(r.ToString());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end P;\n";

// The issue's BORROW twin — the projection is the element itself, not a
// minted string. It is refused for the SAME reason (the nullable `U`), so
// this row separates the nullable reason from the minting one.
const char* kIssueBorrow =
    "module M;\n"
    "import System.Collections.Linq;\n"
    "public class P\n"
    "  public static method Bang(s: string): string => s + \"!\";\n"
    "\n"
    "  public static method Once(k: int): int\n"
    "    using var xs: Array<int> := [3, 1, 22];\n"
    "    using var ws: Array<string> := [\"a\" + k.ToString(), \"bb\" + "
    "k.ToString(), \"a\" + k.ToString(), \"ccc\"];\n"
    "    var t: int := 0;\n"
    "    var m := ws.Max(lambda(s) => (if s.Length > 2 then s else null));\n"
    "    if m <> null then t := m.Length; end if;\n"
    "    return t;\n"
    "  end Once;\n"
    "  public static method Main(): int\n"
    "    var r: int := 0;\n"
    "    for var k in 1 .. 200 do r := Once(k); end for;\n"
    "    Console.WriteLine(r.ToString());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end P;\n";

}  // namespace

// ── Row 1: THE ISSUE'S REPRO, VERBATIM ─────────────────────────────────────
// RED WITHOUT THE FIX: on the base compiler the compile ABORTED with the IR
// verification failure (the `i32` placeholder accumulator's `i32` GEP base),
// so the diagnostic this row asserts was NOT there.
BEZEL_TEST(sema_minmax_nullable_selector_result_10138,
           the_issues_own_repro_is_rejected_spec_14_2) {
    const std::string src = kIssueMint;
    auto r = runAot(src);
    expectRefusedAtCall(r, src, "ws.Max(", "Max", "string?");
}

// ── Row 2: the BORROW twin ────────────────────────────────────────────────
// The projection is the element itself — no minting, so the refusal is the
// nullable-`U` reason alone.
//
// RED WITHOUT THE FIX: the same abort.
BEZEL_TEST(sema_minmax_nullable_selector_result_10138,
           the_borrow_twin_is_rejected_spec_14_2) {
    const std::string src = kIssueBorrow;
    auto r = runAot(src);
    expectRefusedAtCall(r, src, "ws.Max(", "Max", "string?");
}

// ── Row 3: the `Min` twin ─────────────────────────────────────────────────
// The same bound, the other operator.
//
// RED WITHOUT THE FIX: the same abort.
BEZEL_TEST(sema_minmax_nullable_selector_result_10138,
           the_min_twin_is_rejected_spec_14_2) {
    const std::string src =
        "module M;\n"
        "import System.Collections.Linq;\n"
        "public class P\n"
        "  public static method Once(k: int): int\n"
        "    var ws: Array<string> := [\"a\" + k.ToString(), \"bb\" + "
        "k.ToString(), \"ccc\"];\n"
        "    var t: int := 0;\n"
        "    var m := ws.Min(lambda(s) => (if s.Length > 2 then s + \"!\" else "
        "null));\n"
        "    if m <> null then t := m.Length; end if;\n"
        "    return t;\n"
        "  end Once;\n"
        "  public static method Main(): int\n"
        "    var r: int := 0;\n"
        "    for var k in 1 .. 200 do r := Once(k); end for;\n"
        "    Console.WriteLine(r.ToString());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end P;\n";
    auto r = runAot(src);
    expectRefusedAtCall(r, src, "ws.Min(", "Min", "string?");
}

// ── Row 4: a NULLABLE VALUE `U` (`int?`) ───────────────────────────────────
// The same bound, a value-typed projection — #8107's family. The result is
// CONSUMED as a nullable (`r = null` / `r!.ToString()`), which is what
// reaches the broken lowering.
//
// RED WITHOUT THE FIX: the compiler SEGFAULTED (`Emitter::nullablePrimHasValue`
// — #8107's backtrace: the accumulator is an `i32` placeholder, so the result
// is an `i32` where sema typed the nullable carrier, and the force-unwrap's
// `CreateExtractValue` faults). MEASURED on the base: `bezelc` exits 139.
BEZEL_TEST(sema_minmax_nullable_selector_result_10138,
           a_nullable_value_result_is_rejected_spec_14_2) {
    const std::string src =
        "module M;\n"
        "public class C\n"
        "  public static method Main(): int\n"
        "    var arr := new Array<int?>();\n"
        "    arr.Add(1); arr.Add(2);\n"
        "    var r := arr.Min(lambda(x: int?) => x);\n"
        "    if r = null then\n"
        "      Console.WriteLine(\"null\");\n"
        "    else\n"
        "      Console.WriteLine(\"value=\" + r!.ToString());\n"
        "    end if;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    auto r = runAot(src);
    expectRefusedAtCall(r, src, "arr.Min(", "Min", "int?");
}

// ── Row 5: #8107's VERBATIM repro (`Guid?`) ─────────────────────────────────
// #8107's own program, transcribed: the nullable GUID selector, the result
// consumed as a nullable.
//
// RED WITHOUT THE FIX: the compiler SEGFAULTED (exit 139,
// `Emitter::nullablePrimHasValue`) — #8107's exact backtrace.
BEZEL_TEST(sema_minmax_nullable_selector_result_10138,
           the_8107_guid_repro_is_rejected_spec_14_2) {
    const std::string src =
        "module M;\n"
        "public class C\n"
        "  public static method Main(): int\n"
        "    var arr := new Array<Guid?>();\n"
        "    arr.Add(Guid.Parse(\"01020304-0506-0708-090a-0b0c0d0e0f10\"));\n"
        "    arr.Add(Guid.Parse(\"00000000-0000-0000-0000-000000000000\"));\n"
        "    var r := arr.Min(lambda(x: Guid?) => x);\n"
        "    if r = null then\n"
        "      Console.WriteLine(\"null\");\n"
        "    else\n"
        "      Console.WriteLine(\"value=\" + r!.ToString());\n"
        "    end if;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    auto r = runAot(src);
    expectRefusedAtCall(r, src, "arr.Min(", "Min", "Guid?");
}

// ── Row 6: a NULLABLE RECORD `U` (`Pt?`) ───────────────────────────────────
// #8107's second family: a nullable RECORD projection, consumed as a
// nullable.
//
// RED WITHOUT THE FIX: the compiler SEGFAULTED (exit 139,
// `Emitter::nullablePrimHasValue`).
BEZEL_TEST(sema_minmax_nullable_selector_result_10138,
           a_nullable_record_result_is_rejected_spec_14_2) {
    const std::string src =
        "module M;\n"
        "import System.Collections.Linq;\n"
        "public record Pt(tag: int, cents: int): IComparable<Pt>\n"
        "  public method CompareTo(other: Pt): int\n"
        "    if cents < other.cents then return -1; end if;\n"
        "    if cents > other.cents then return 1; end if;\n"
        "    return 0;\n"
        "  end CompareTo;\n"
        "end Pt;\n"
        "public class C\n"
        "  public static method Main(): int\n"
        "    var arr := new Array<Pt?>();\n"
        "    arr.Add(new Pt(1, 30)); arr.Add(new Pt(2, 10));\n"
        "    var r := arr.Min(lambda(x: Pt?) => x);\n"
        "    if r = null then\n"
        "      Console.WriteLine(\"null\");\n"
        "    else\n"
        "      Console.WriteLine(\"value=\" + r!.tag.ToString());\n"
        "    end if;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    auto r = runAot(src);
    expectRefusedAtCall(r, src, "arr.Min(", "Min", "Pt?");
}

// ── Row 7: the named boundary control (lane contract §7) ───────────────────
// What the fix must NOT refuse:
//   * a NON-NULLABLE projection — `Max(lambda(s) => s + "!")` over an
//     `Array<string>`, the §5.1 selector form, which still answers the
//     maximum ("ccc!") and the minimum ("a");
//   * a NULLABLE ELEMENT with a NON-NULLABLE projection — the bound falls on
//     `U`, not on `T` (the conformance corpus case `l5_1_9912`).
// GREEN on the base; RED under a plausible wrong fix that refuses the
// selector form wholesale, or that reads the bound on the ELEMENT type.
// The row LOOPS 200 times under the CHECKED AOT path (ASan + LSan), so a
// per-call leak cannot hide under the sanitizer's noise floor.
BEZEL_TEST(sema_minmax_nullable_selector_result_10138,
           a_non_null_result_is_still_admitted_spec_5_1) {
    auto r = runAotChecked(
        "module M;\n"
        "import System.Collections.Linq;\n"
        "public class P\n"
        "  public static method Main(): int\n"
        "    var total := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var ws: Array<string> := [\"a\", \"bb\", \"ccc\"];\n"
        "      var mx := ws.Max(lambda(s) => s + \"!\");\n"
        "      var mn := ws.Min(lambda(s) => s);\n"
        "      total := total + mx.Length + mn.Length;\n"
        "      var ns: Array<string?> := [\"a\", null];\n"
        "      total := total + ns.Max(lambda(s: string?) => \"x\").Length;\n"
        "    end for;\n"
        "    Console.WriteLine(total);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end P;\n");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // per iteration: "ccc!".Length = 4, "a".Length = 1, "x".Length = 1;
    // times 200.
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("1200\n"));
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: LeakSanitizer") ==
                      std::string::npos);
}
