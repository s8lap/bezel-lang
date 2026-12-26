// Codegen — a RECORD CONSTRUCTION evaluates its named arguments in the
// record's DECLARATION order, not in call-site textual order (#11502).
//
// §22.5 (v0.377), *Evaluation order*, QUOTED: "A call's supplied argument
// expressions are evaluated in call-site textual order — left to right as
// written, for positional and named arguments alike; naming an argument
// changes which parameter it binds to, never when it runs
// (`M(b := Next(), a := Next())` evaluates the `b` expression first)". The
// same section's binding rule covers "a call, a `new` expression, and a
// record construction alike".
//
// THE DEFECT (measured on the base, dded908d0). The record construction's
// positional fast path walked the record's FIELDS in declaration order and
// lowered each field's argument where it found it, so the arguments ran in
// declaration order: `new R(B := Next(), A := Next())` ran `A`'s expression
// first and printed `2,1,2` where §22.5 requires `2,2,1` (the `B`
// expression is written first, so it runs first and takes 1; the `A`
// expression runs second and takes 2). The VALUES were right — the binding
// was right — only the ORDER was wrong, so the defect was silent.
//
// THE FIX. The fast path now walks the ARGUMENTS in written order and does
// each one's field work at its own position; the binding is unchanged. The
// shape is the one an ordinary call already uses (`buildOrderedArgs` walks
// the arguments in written order and binds the results to the formals
// afterwards) — which is why the same named arguments on a method call
// evaluate in the written order (row (g), the control that locates the
// defect).
//
// ORACLE. Every row prints the number of times the side-effecting argument
// expression ran and the values it produced, so the ORDER is observable;
// the ASan row (e) additionally asserts that a runtime-built string in a
// NAMED argument is discharged exactly once.
//
// FAIL-WITHOUT: rows (a)-(f) are red on the base (the arguments ran in
// declaration order; the named spelling leaked its string). Rows (g) and
// (h) are the suite's TWO boundary controls: they are green on the base (an
// ordinary call and a record with an explicit constructor already evaluate
// in written order) and are red under a wrong fix that reorders those
// paths too.

#include "support/aot_support.hpp"   // runAot / runAotOut / runAotChecked
#include "support/aot_result_asserts.hpp"   // checkedToolchainSkipped
#include "test_harness.hpp"

#include <iostream>
#include <string>

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;
using bezel::test::runAotOut;

namespace {

// The program's stdout carries the counter and the values. `runAotOut`
// strips the single trailing line-ending, so the expectation is
// platform-independent; a run that did not produce a program prints a
// marker instead, so a compile failure is never read as a pass.
std::string out(const std::string& src) { return runAotOut(src); }

// The same, for a result the harness already has (the ASan leg): strip the
// single trailing line-ending `Console.WriteLine` appends.
std::string trimmed(const std::string& text) {
    std::string t = text;
    if (!t.empty() && t.back() == '\n') {
        t.pop_back();
        if (!t.empty() && t.back() == '\r') t.pop_back();
    }
    return t;
}

// The MEMORY oracle. The harness attaches a sanitizer report to a diagnostic
// when one fired (a leak, a use-after-free, a double release), and the
// report's text is the oracle — NOT the bare exit code, which a program may
// legitimately return. LeakSanitizer prints a SUMMARY line only when it
// finds a leak, so "no summary" is 0 allocations / 0 bytes.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    std::string text;
    for (const auto& d : r.diagnostics.diagnostics()) {
        text += d.message;
        text += '\n';
    }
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
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("use-after-free") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("double-free") == std::string::npos);
}

// The record under construction: two positional components, so the named
// spelling has something to reorder.
const char* const kRec = "public record R(A: int, B: int);\n";

std::string program(const char* decls, const char* body,
                    const char* members = "") {
    return std::string("module M;\nimport System;\n") + decls +
           "public class Program\n"
           "  public static N: int := 0;\n"
           "  public static method Main(): int\n" +
           body +
           "    return 0;\n"
           "  end Main;\n"
           "  static method Next(): int\n"
           "    N := N + 1;\n"
           "    return N;\n"
           "  end Next;\n" +
           members +
           "end Program;\n";
}

}  // namespace

// ---------------------------------------------------------------------------
// (a) PRIMARY REPRO — §22.5: the named arguments run in the order they are
//     written.
// ---------------------------------------------------------------------------

// §22.5: `new R(B := Next(), A := Next())` evaluates the `B` expression
// first — it takes 1 — and the `A` expression second — it takes 2 — so
// `r.B` is 1 and `r.A` is 2.
//
// RED on the base: the counter reached 2 and the values were `1` and `2`
// the other way round (`2,1,2`), because the record's DECLARATION order
// decided the evaluation.
BEZEL_TEST(record_named_args_textual_order_11502,
           named_args_textual_order_22_5) {
    BEZEL_EXPECT_EQ(out(program(kRec,
        "    var r := new R(B := Next(), A := Next());\n"
        "    Console.WriteLine($\"{N},{r.A},{r.B}\");\n")),
        "2,2,1");
}

// ---------------------------------------------------------------------------
// (b) Three components, named in reverse order — every argument runs in its
//     written position.
// ---------------------------------------------------------------------------

// §22.5: `new R3(C := Next(), A := Next(), B := Next())` runs `C`'s
// expression first (1), `A`'s second (2) and `B`'s third (3).
//
// RED on the base: `3,1,2,3` — the declaration order ran `A`, `B`, `C`.
BEZEL_TEST(record_named_args_textual_order_11502,
           named_args_textual_order_three_22_5) {
    BEZEL_EXPECT_EQ(out(program("public record R3(A: int, B: int, C: int);\n",
        "    var r := new R3(C := Next(), A := Next(), B := Next());\n"
        "    Console.WriteLine($\"{N},{r.A},{r.B},{r.C}\");\n")),
        "3,2,3,1");
}

// ---------------------------------------------------------------------------
// (c) A GENERIC record — the same rule at an instantiation.
// ---------------------------------------------------------------------------

// §22.5: the rule is about the argument EXPRESSIONS, whatever the record's
// type arguments are.
//
// RED on the base: `2,1,2` — the declaration order decided the evaluation.
BEZEL_TEST(record_named_args_textual_order_11502,
           named_args_textual_order_generic_22_5) {
    BEZEL_EXPECT_EQ(out(program("public record RG<T>(A: T, B: T);\n",
        "    var r := new RG<int>(B := Next(), A := Next());\n"
        "    Console.WriteLine($\"{N},{r.A},{r.B}\");\n")),
        "2,2,1");
}

// ---------------------------------------------------------------------------
// (d) An OWNED value — a string built at run time (§37.8).
// ---------------------------------------------------------------------------

// §22.5: the string argument is an expression like any other — it runs in
// its written position, and it takes the value of that position.
//
// RED on the base: `2,v1,v2` — the declaration order ran `A`'s expression
// first, so `A` took `v1`.
BEZEL_TEST(record_named_args_textual_order_11502,
           named_args_textual_order_string_22_5) {
    BEZEL_EXPECT_EQ(out(program("public record RS(A: string, B: string);\n",
        "    var r := new RS(B := NextS(), A := NextS());\n"
        "    Console.WriteLine($\"{N},{r.A},{r.B}\");\n",
        "  static method NextS(): string\n"
        "    N := N + 1;\n"
        "    return $\"v{N}\";\n"
        "  end NextS;\n")),
        "2,v2,v1");
}

// ---------------------------------------------------------------------------
// (e) The ASan leg — an owned value in a NAMED argument is discharged
//     exactly once (§37.8 / §9.7).
// ---------------------------------------------------------------------------

// §37.8: the record's string component carries the +1 the producer minted,
// and the record's scope-end release gives it back — ONCE.
//
// RED on the base: the NAMED spelling leaked the string on every
// construction. MEASURED on the base (dded908d0), this exact program under
// ASan/LSan over 200 constructions: "SUMMARY: AddressSanitizer: 13600
// byte(s) leaked in 800 allocation(s)"; the POSITIONAL spelling of the same
// program leaked NOTHING on the base, and this program leaks NOTHING here.
// The cause: the escape-analysis proof that admits the record local for that
// release declined the NAMED spelling (it paired the arguments with the
// fields by POSITION), so the scope-end release was never registered.
BEZEL_TEST(record_named_args_textual_order_11502,
           named_args_string_no_leak_37_8) {
    JitResult r = runAotChecked(
        "module M;\nimport System;\n"
        "public record RS(A: string, B: string);\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      var q := new RS(B := NextS(), A := NextS());\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(\"done\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "  static method NextS(): string\n"
        "    return $\"v\";\n"
        "  end NextS;\n"
        "end Program;\n");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    assertNoLeak(r);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(trimmed(r.stdoutText), std::string("done"));
}

// ---------------------------------------------------------------------------
// (f) A NULLABLE REFERENCE component — the same rule for a wrapped value.
// ---------------------------------------------------------------------------

// §22.5: the rule is about the argument EXPRESSIONS; a nullable component
// does not change it.
//
// RED on the base: `2,v1,v2` — the declaration order decided the
// evaluation.
BEZEL_TEST(record_named_args_textual_order_11502,
           named_args_textual_order_nullable_ref_22_5) {
    BEZEL_EXPECT_EQ(out(program("public record RNR(A: string?, B: string?);\n",
        "    var r := new RNR(B := NextS(), A := NextS());\n"
        "    Console.WriteLine($\"{N},{r.A},{r.B}\");\n",
        "  static method NextS(): string\n"
        "    N := N + 1;\n"
        "    return $\"v{N}\";\n"
        "  end NextS;\n")),
        "2,v2,v1");
}

// ---------------------------------------------------------------------------
// (g) CONTROL — an ordinary METHOD call with named arguments already
//     evaluates in the written order, and must KEEP doing so.
// ---------------------------------------------------------------------------

// §22.5: "naming an argument changes which parameter it binds to, never
// when it runs (`M(b := Next(), a := Next())` evaluates the `b` expression
// first)". This is the row that LOCATES the defect: the same named
// arguments, the same side effects, the same compiler — and the method
// call evaluates in the written order.
//
// GREEN on the base (the method path was always right) and RED under a
// wrong fix that reorders the call path as well.
BEZEL_TEST(record_named_args_textual_order_11502,
           method_call_named_args_stay_textual_22_5) {
    BEZEL_EXPECT_EQ(out(program("",
        "    Console.WriteLine($\"{N},{M(b := Next(), a := Next())}\");\n",
        "  static method M(a: int, b: int): int\n"
        "    return a * 10 + b;\n"
        "  end M;\n")),
        "0,21");
}

// ---------------------------------------------------------------------------
// (h) CONTROL — a record with an EXPLICIT constructor already evaluates its
//     named arguments in the written order, and must KEEP doing so.
// ---------------------------------------------------------------------------

// §22.5: the rule covers "a call, a `new` expression, and a record
// construction alike". A record with a declared constructor lowers its
// arguments through the ordered-argument builder, which walks them in
// written order — the shape the fixed fast path now matches.
//
// GREEN on the base (that path was always right) and RED under a wrong fix
// that reorders it too.
BEZEL_TEST(record_named_args_textual_order_11502,
           explicit_ctor_named_args_stay_textual_22_5) {
    BEZEL_EXPECT_EQ(out(program(
        "public record RE\n"
        "  public A: int;\n"
        "  public B: int;\n"
        "  public constructor(a: int, b: int)\n"
        "    this.A := a;\n"
        "    this.B := b;\n"
        "  end constructor;\n"
        "end RE;\n",
        "    var r := new RE(b := Next(), a := Next());\n"
        "    Console.WriteLine($\"{N},{r.A},{r.B}\");\n")),
        "2,2,1");
}
