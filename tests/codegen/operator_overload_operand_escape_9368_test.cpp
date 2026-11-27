// fix #9368 (§25 *Operator overloading*, §28.3 *Producers*, §28.9 *Runtime-
// managed types*, §35.2 *Choice members*, v0.360): a RECORD or VALUE-LIKE
// CHOICE local passed as an OPERAND of a USER OPERATOR OVERLOAD that returns
// or stores it is RELEASED at scope end while the copy lives on — a
// heap-use-after-free.
//
// THE DEFECT. §25 declares an operator overload a `public static` METHOD
// ("Operators are declared as `public static` methods using the `operator`
// keyword"), so an operator call is a CALL: its operands are passed exactly
// like arguments to a method (§28.3), BY VALUE, and a by-value pass retains
// nothing (§9.7 / §35.4) — the callee's copy SHARES the caller's +1. The
// author-written body may RETURN the operand (`operator +(a, b) => a`) or
// STORE it, and then the caller's scope-end release frees a payload the copy
// still names.
//
// The CALLER-side escape walk did not know that: `StringEscapeWalker::expr`'s
// `BinaryExpr` arm read BOTH operands of a `BinaryExpr` as SAFE reads ("Concat
// / comparison: both operands are non-consuming reads"), which is right for an
// INTRINSIC operator and wrong for a user overload. The plain method-call twin
// of the same shape never reached that arm — it is a `CallExpr`, and
// `walkCallArgs` reads a by-value value-shaped argument as a safe read only
// when the callee provably does not let the parameter outlive the call
// (`valueArgNonEscaping` → `isCalleeValueParamNonEscaping`).
//
// MEASURED on the base (r30-c1 @ a2cd4bf2e), 200 iterations, `bezelc
// --sanitize=address --link=system`: `AddressSanitizer: heap-use-after-free`
// in `bz$M.Holder$ReadF` for the record repro, the choice repro, the
// operator-stores repro and the compound-assignment repro — every one of them
// a READ of the surviving copy after the local's scope-end release freed the
// string. The compound assignment's LEFT operand (§25.1: `x op= e` is
// `x := x op e`, so the TARGET's value is the operator's argument at position
// 0) is the same shape: the operator's body may store that argument, and the
// target's own scope-end release then frees what the stored copy names. The
// plain method-call twin and the plain-assignment twin LEAK on the base
// instead (the same 7600 B / 400 allocations): they keep the local alive, so
// nothing dangles.
//
// THE FIX. The operator's operand now uses the ordinary call argument's rule
// and not a second one: it is a safe read only when the operator's parameter
// at that position provably does not outlive the call (the same
// `isCalleeValueParamNonEscaping` analysis the ordinary by-value argument
// uses). Otherwise it is an ESCAPE and the caller keeps its +1 — the leak
// direction, and exactly the verdict the plain method-call twin of the repro
// already gets.
//
// ORACLE. The AOT family (`runAotCheckedLenient`) — the shipping AOT path,
// never the deprecated in-process JIT harness. The rows run under the
// LENIENT oracle because their programs hold a runtime-managed payload the
// COPY does not own: a record value stored into a CLASS FIELD does not
// transfer the payload's ownership (§9.7 / §28.9), so the source local keeps
// its +1 and the payload leaks — 7600 B / 400 allocations over the 200
// iterations, on the base AND with the fix, and identically for the plain
// method-call twin. That leak is a SEPARATE, PRE-EXISTING defect (it is the
// plain assignment's behaviour too, with no operator involved); the
// AddressSanitizer net over the GENERATED module (use-after-free,
// out-of-bounds) stays ON, and every row asserts the program's own stdout and
// exit code, so a silent zero-fill cannot pass. The first row LOOPS (200
// iterations, the issue's own repro) so the defect cannot hide under the
// sanitizer's noise.
//
// FAIL-WITHOUT. Every row here is RED on the base (r30-c1 @ a2cd4bf2e): the
// program aborts with the heap-use-after-free above (`ran == false`). GREEN
// with the fix.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotCheckedLenient;

namespace {

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired. `runAotChecked` reports an abort and any sanitizer report as
// `ran == false`.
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

// THE ISSUE'S REPRO (§25 / §28.3 / §28.9, v0.360), verbatim. A RECORD local
// `s` is an operand of a user `operator +` that RETURNS its first operand;
// the result is stored in a class field and read AFTER the local's scope
// ends.
//
// RED on the base (r30-c1 @ a2cd4bf2e): `AddressSanitizer:
// heap-use-after-free` in `bz$M.Holder$ReadF`; the expected output is `1200`
// (200 iterations × (1 from the assignment + 5 from the stored tag's length)).
BEZEL_TEST(operator_overload_operand_escape_9368,
           repro_record_operand_returned_spec_25) {
    auto r = runAotCheckedLenient(
        "module M; import System; import System.Collections.Generic; "
        "public record Tag(n: string) "
        "  public static pure method operator +(a: Tag, b: Tag): Tag => a; "
        "end Tag; "
        "public class Holder "
        "  public _f: Tag := new Tag(\"\"); "
        "  public method ReadF(): int => _f.n.Length; "
        "end Holder; "
        "public class Program "
        "  public static method Main() "
        "    var i := 0; "
        "    var total := 0; "
        "    while i < 200 do "
        "      using var h := new Holder(); "
        "      do "
        "        var s := new Tag(\"p\" + (i + 1000).ToString()); "
        "        h._f := s + new Tag(\"x\"); "
        "        total := total + 1; "
        "      end; "
        "      total := total + h.ReadF(); "
        "      i := i + 1; "
        "    end; "
        "    Console.WriteLine(total); "
        "  end Main; "
        "end Program;");
    didNotCrash(r, 0, "1200\n");
}

// The REPRO with the operator's body STORING its operand instead of
// returning it (§25: the body is author-written, and a field store of a
// value-shaped parameter is a RAW aggregate copy — no retain — so the stored
// copy aliases the caller's +1).
//
// RED on the base (r30-c1 @ a2cd4bf2e): the same heap-use-after-free in
// `bz$M.Holder$ReadF`.
BEZEL_TEST(operator_overload_operand_escape_9368,
           repro_record_operand_stored_spec_25) {
    auto r = runAotCheckedLenient(
        "module M; import System; import System.Collections.Generic; "
        "public record Tag(n: string) "
        "  public static method operator +(a: Tag, b: Tag): Tag "
        "    Store.The._f := a; "
        "    return a; "
        "  end operator +; "
        "end Tag; "
        "public class Holder "
        "  public _f: Tag := new Tag(\"\"); "
        "  public method ReadF(): int => _f.n.Length; "
        "end Holder; "
        "public class Store "
        "  public static readonly The: Holder := new Holder(); "
        "end Store; "
        "public class Program "
        "  public static method Main() "
        "    var i := 0; "
        "    var total := 0; "
        "    while i < 200 do "
        "      using var h := new Holder(); "
        "      do "
        "        var s := new Tag(\"p\" + (i + 1000).ToString()); "
        "        h._f := s + new Tag(\"x\"); "
        "        total := total + 1; "
        "      end; "
        "      total := total + h.ReadF(); "
        "      i := i + 1; "
        "    end; "
        "    Console.WriteLine(total); "
        "  end Main; "
        "end Program;");
    didNotCrash(r, 0, "1200\n");
}

// The CHOICE repro (§35.2: a choice body admits what an enum body admits,
// operator overloads included; §35.4: a `string` payload is
// classification-neutral, so the choice is VALUE-LIKE and copyable). The
// choice local `s` is the operator's operand and the result outlives it.
//
// RED on the base (r30-c1 @ a2cd4bf2e): the same heap-use-after-free in
// `bz$M.Holder$ReadF`.
BEZEL_TEST(operator_overload_operand_escape_9368,
           repro_choice_operand_returned_spec_35_2) {
    auto r = runAotCheckedLenient(
        "module M; import System; import System.Collections.Generic; "
        "public choice Shape Circle(r: int), Named(n: string); "
        "  public static pure method operator +(a: Shape, b: Shape): Shape "
        "    => a; "
        "end Shape; "
        "public class Holder "
        "  public _f: Shape := Shape.Circle(0); "
        "  public method ReadF(): int => "
        "    (case _f of Named(n) => n.Length, Circle(r) => 0); "
        "end Holder; "
        "public class Program "
        "  public static method Main() "
        "    var i := 0; "
        "    var total := 0; "
        "    while i < 200 do "
        "      using var h := new Holder(); "
        "      do "
        "        var s := Shape.Named(\"p\" + (i + 1000).ToString()); "
        "        h._f := s + Shape.Circle(1); "
        "        total := total + 1; "
        "      end; "
        "      total := total + h.ReadF(); "
        "      i := i + 1; "
        "    end; "
        "    Console.WriteLine(total); "
        "  end Main; "
        "end Program;");
    didNotCrash(r, 0, "1200\n");
}

// The COMPOUND-ASSIGNMENT spelling (§25.1: "`x op= e` is equivalent to
// `x := x op e`"; §25.2: the operator overload is invoked for it). The
// operator returns its SECOND operand, so the right-hand local `t` is the
// value that outlives `t`'s own scope.
//
// RED on the base (r30-c1 @ a2cd4bf2e): the same heap-use-after-free in
// `bz$M.Holder$ReadF`.
BEZEL_TEST(operator_overload_operand_escape_9368,
           repro_compound_assignment_operand_spec_25_1) {
    auto r = runAotCheckedLenient(
        "module M; import System; import System.Collections.Generic; "
        "public record Tag(n: string) "
        "  public static pure method operator +(a: Tag, b: Tag): Tag => b; "
        "end Tag; "
        "public class Holder "
        "  public _f: Tag := new Tag(\"\"); "
        "  public method ReadF(): int => _f.n.Length; "
        "end Holder; "
        "public class Program "
        "  public static method Main() "
        "    var i := 0; "
        "    var total := 0; "
        "    while i < 200 do "
        "      using var h := new Holder(); "
        "      do "
        "        var s := new Tag(\"p\" + (i + 1000).ToString()); "
        "        var t := new Tag(\"q\" + (i + 2000).ToString()); "
        "        s += t; "
        "        h._f := s; "
        "        total := total + 1; "
        "      end; "
        "      total := total + h.ReadF(); "
        "      i := i + 1; "
        "    end; "
        "    Console.WriteLine(total); "
        "  end Main; "
        "end Program;");
    didNotCrash(r, 0, "1200\n");
}

// The COMPOUND-ASSIGNMENT spelling, LEFT operand (§25.1: the compound forms
// "desugar mechanically to read-modify-write using the underlying binary
// operator's overload"; §6.6: "`x op= e` is equivalent to `x := x op e`" — so
// the TARGET's value is the operator's argument at position 0). The operator
// stores its FIRST operand and returns it, so the value the field names is
// the one the target's own scope-end release frees.
//
// RED on the base (r30-c1 @ a2cd4bf2e): the same heap-use-after-free in
// `bz$M.Holder$ReadF`.
BEZEL_TEST(operator_overload_operand_escape_9368,
           repro_compound_assignment_lhs_operand_spec_25_1) {
    auto r = runAotCheckedLenient(
        "module M; import System; import System.Collections.Generic; "
        "public record Tag(n: string) "
        "  public static method operator +(a: Tag, b: Tag): Tag "
        "    Store.The._f := a; "
        "    return a; "
        "  end operator +; "
        "end Tag; "
        "public class Holder "
        "  public _f: Tag := new Tag(\"\"); "
        "  public method ReadF(): int => _f.n.Length; "
        "end Holder; "
        "public class Store "
        "  public static readonly The: Holder := new Holder(); "
        "end Store; "
        "public class Program "
        "  public static method Main() "
        "    var i := 0; "
        "    var total := 0; "
        "    while i < 200 do "
        "      do "
        "        var s := new Tag(\"p\" + (i + 1000).ToString()); "
        "        var t := new Tag(\"q\" + (i + 2000).ToString()); "
        "        s += t; "
        "        total := total + 1; "
        "      end; "
        "      total := total + Store.The.ReadF(); "
        "      i := i + 1; "
        "    end; "
        "    Console.WriteLine(total); "
        "  end Main; "
        "end Program;");
    didNotCrash(r, 0, "1200\n");
}

// The COMPOUND-ASSIGNMENT spelling, LEFT operand stored, RIGHT operand
// returned (§25.1 / §6.6 — the operator's arguments at positions 0 and 1).
// The operator's body keeps the LEFT operand's value alive in a field and
// hands back the RIGHT one, so the target's slot ends up naming the right
// operand's value.
//
// RED on the base (r30-c1 @ a2cd4bf2e): the target's scope-end release and
// the right operand's own scope-end release both discharge the RIGHT
// operand's value (the by-value pass retained nothing, so the two holders
// share one +1) — a double release, reported by the runtime's §28.9
// over-release check as "refcount over-release".
BEZEL_TEST(operator_overload_operand_escape_9368,
           repro_compound_assignment_lhs_stored_spec_25_1) {
    auto r = runAotCheckedLenient(
        "module M; import System; import System.Collections.Generic; "
        "public record Tag(n: string) "
        "  public static method operator +(a: Tag, b: Tag): Tag "
        "    Store.The._f := a; "
        "    return b; "
        "  end operator +; "
        "end Tag; "
        "public class Holder "
        "  public _f: Tag := new Tag(\"\"); "
        "  public method ReadF(): int => _f.n.Length; "
        "end Holder; "
        "public class Store "
        "  public static readonly The: Holder := new Holder(); "
        "end Store; "
        "public class Program "
        "  public static method Main() "
        "    var i := 0; "
        "    var total := 0; "
        "    while i < 200 do "
        "      do "
        "        var s := new Tag(\"p\" + (i + 1000).ToString()); "
        "        var t := new Tag(\"q\" + (i + 2000).ToString()); "
        "        s += t; "
        "        total := total + 1; "
        "      end; "
        "      total := total + Store.The.ReadF(); "
        "      i := i + 1; "
        "    end; "
        "    Console.WriteLine(total); "
        "  end Main; "
        "end Program;");
    didNotCrash(r, 0, "1200\n");
}

// THE BOUNDARY CONTROL — the plain method-call twin of the repro: the SAME
// by-value pass of the SAME record type to an ordinary `public static`
// METHOD that returns its parameter. This is the shape the operator path must
// MATCH (§25: an operator overload is a `public static` method), and the shape
// the fix must not break.
//
// It is green on the base (the plain call path already keeps the local
// alive), so it is the suite's ASan-leg BOUNDARY CONTROL: it pins that the
// operator's new rule did not change the ordinary call path's verdict, and
// it would go RED under a plausible wrong fix — one that made the operator's
// operand RETAIN (a double free) or one that armed the local's scope-end
// release for the by-value pass (the use-after-free this issue is about).
//
// RED under a wrong fix that releases the twin's local: `AddressSanitizer:
// heap-use-after-free` in `bz$M.Holder$ReadF`.
BEZEL_TEST(operator_overload_operand_escape_9368,
           boundary_twin_plain_method_call_spec_28_3) {
    auto r = runAotCheckedLenient(
        "module M; import System; import System.Collections.Generic; "
        "public record Tag(n: string) "
        "  public static pure method Take(a: Tag): Tag => a; "
        "end Tag; "
        "public class Holder "
        "  public _f: Tag := new Tag(\"\"); "
        "  public method ReadF(): int => _f.n.Length; "
        "end Holder; "
        "public class Program "
        "  public static method Main() "
        "    var i := 0; "
        "    var total := 0; "
        "    while i < 200 do "
        "      using var h := new Holder(); "
        "      do "
        "        var s := new Tag(\"p\" + (i + 1000).ToString()); "
        "        h._f := Tag.Take(s); "
        "        total := total + 1; "
        "      end; "
        "      total := total + h.ReadF(); "
        "      i := i + 1; "
        "    end; "
        "    Console.WriteLine(total); "
        "  end Main; "
        "end Program;");
    didNotCrash(r, 0, "1200\n");
}

}  // namespace
