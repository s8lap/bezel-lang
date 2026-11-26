// Regression tests for #9483 — a bound method reference over a NARROWED
// NULLABLE value-shaped receiver (`o: Shape?` / `Pt?` after `o <> null`)
// captured the OPTIONAL WRAPPER instead of the receiver's value.
//
// THE DEFECT (MEASURED on this fix's parent, r30-c1 @ 12b455424).
//
// §27.6 (v0.360) binds a method reference over a value-shaped receiver "by
// copy for value-shaped receivers — a record, an enum, a copyable choice, …",
// and §22.6 (v0.360) says of the receiver's READ: "a read of a binding §7.4 has
// narrowed non-null is of its non-nullable type".
//
// A NARROWED NULLABLE value-shaped receiver lowers to the tagged-optional
// `{i8 hasValue; T}` CARRIER, but the §27.6 formation captured the receiver's
// lowered value VERBATIM — so the capture held the CARRIER while the thunk
// loaded the capture cell's env block as the receiver's own struct (the
// receiver's VALUE). The tag byte was therefore read as the receiver's first
// field.
//
//   the issue's own choice repro (`p01`): "ERROR: AddressSanitizer: SEGV on
//   unknown address 0x00015fff8001 … in bz$M.Shape$Size … #1 thunk$0 bezel" —
//   the choice's case match read the carrier's tag as the case tag.
//   the issue's own record repro (`p02`): printed `-96`, expected `-93` —
//   `Pt(x: int, y: int)`'s `Sum` returned 4 instead of 7: the carrier's
//   `hasValue` byte was read as `x` (1) and the real `x` (3) as `y`.
//
// The CALL spelling was never affected: the call path has always unwrapped
// the carrier (the #2106 fix in LlvmBackend_Calls2.cpp: "a flow-narrowed
// nullable VALUE-type receiver … lowers to its tagged-optional
// `{i8 hasValue; T payload}` struct, but sema has typed the receiver as the
// non-nullable T (the narrowing). Form `this` from the unwrapped payload").
// Only the REFERENCE form captured the carrier.
//
// THE FIX (src/codegen/LlvmBackend_Exprs.cpp + the shared predicate in
// src/codegen/LlvmBackend_ValueShapedMRef.hpp): the §27.6 formation unwraps
// the receiver's carrier — guarded by the EXACT carrier of the receiver's own
// nullable type, so a receiver that is not the carrier is untouched — and the
// capture's OWNERSHIP is computed from the receiver's NON-NULLABLE type (§22.6
// again), so the capture takes its own +1 on the receiver's runtime-managed
// payload and discharges it in the cell's env disposer (the #9442 machinery).
//
// §7.4 (v0.360) is what makes the unwrap sound: "Member access, method calls,
// and indexing on a nullable value are compile errors unless the compiler has
// narrowed it to non-null" — so a member access over a nullable value that
// sema ACCEPTED has a receiver the compiler HAS narrowed non-null (the
// un-narrowed spelling is a compile error; ROW 6 pins that diagnostic).
//
// ORACLE: `runAot` — the rows' subject is the CAPTURED VALUE (a crash and a
// wrong value), not a leak, and `runAot` is the oracle for that: it runs the
// program and reports the program's own output and exit code, and a SEGV
// flips `ran` to false ("runAot: program terminated by signal N"). The
// leak leg is deliberately NOT asserted here: the leak these rows' programs
// would show is a PRE-EXISTING defect of its own (a nullable record local's
// and a by-value record temporary's runtime-managed payload is never released
// — measured with NO method reference at all, so it is independent of this
// fix) and is filed separately.
//
// The rows LOOP 200× (the issue's own repro count) so that a per-iteration
// defect cannot hide under the first iteration's noise, and each asserts the
// program's EXACT stdout and exit code — so a silent zero-fill cannot pass.
//
// FAIL-WITHOUT / PASS-WITH: every RED row below is RED on the base
// (r30-c1 @ 12b455424) — the choice rows SEGV in `bz$M.Shape$Size` through
// `thunk$0`, the record rows print the wrong value. The one CONTROL row
// (the un-narrowed receiver) is GREEN on the base — it pins the §7.4
// diagnostic the fix must not change.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program ran to completion: it compiled, it exited normally with the
// program's own exit code and the exact expected output, and neither
// AddressSanitizer nor LeakSanitizer fired (the ASan-leg check, as the
// neighbouring #9442 rows do it). A toolchain SKIP fails the row instead of
// passing it silently.
void expectRan(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// ---- ROW 1: the issue's own CHOICE repro, LOOPED --------------------------
//
// A bound method reference over a CHOICE receiver narrowed by `o <> null`,
// formed inside a callee that receives the choice by value.
//
// RED on the base (r30-c1 @ 12b455424): "ERROR: AddressSanitizer: SEGV … in
// bz$M.Shape$Size … #1 thunk$0 bezel". GREEN with the fix.
//
// The expected total: one iteration is `a() + b() * 10 + c() * 100 + d()` =
// 7 + 5 × 10 + (−1) × 100 + 0 = −43, and the loop runs 200 times ⇒ −8600.
BEZEL_TEST(bound_method_ref_nullable_receiver_9483,
           choice_receiver_narrowed_null_captures_the_value_spec_27_6_7_4) {
    const std::string source =
        "module M; import System;\n"
        "public choice Shape Circle(r: int), Named(n: string);\n"
        "  public method Size(): int => (case this of Named(n) => n.Length, "
        "Circle(r) => r);\n"
        "end Shape;\n"
        "public class Program\n"
        "  private static method Make(o: Shape?): () -> int\n"
        "    if o <> null then\n"
        "      var f: () -> int := o.Size;\n"
        "      return f;\n"
        "    end;\n"
        "    return lambda() => -1;\n"
        "  end Make;\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      var a := Make(Shape.Circle(7));\n"
        "      var b := Make(Shape.Named(\"hello\"));\n"
        "      var c := Make(null);\n"
        "      var d := Make(Shape.Circle(0));\n"
        "      total := total + a() + b() * 10 + c() * 100 + d();\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectRan(runAot(source), 0, "-8600\n");
}

// ---- ROW 2: the issue's own RECORD repro, LOOPED --------------------------
//
// The record twin of row 1 — the same shape over a `record` receiver.
//
// RED on the base (r30-c1 @ 12b455424): printed `-96` per iteration (the
// carrier's `hasValue` byte read as `x`), expected `-93`. GREEN with the fix.
//
// The expected total: one iteration is `a() + c() * 100` = 7 + (−1) × 100 =
// −93, and the loop runs 200 times ⇒ −18600.
BEZEL_TEST(bound_method_ref_nullable_receiver_9483,
           record_receiver_narrowed_null_captures_the_value_spec_27_6_7_4) {
    const std::string source =
        "module M; import System;\n"
        "public record Pt(x: int, y: int)\n"
        "  public method Sum(): int => x + y;\n"
        "end Pt;\n"
        "public class Program\n"
        "  private static method Make(o: Pt?): () -> int\n"
        "    if o <> null then\n"
        "      var f: () -> int := o.Sum;\n"
        "      return f;\n"
        "    end;\n"
        "    return lambda() => -1;\n"
        "  end Make;\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      var a := Make(new Pt(3, 4));\n"
        "      var c := Make(null);\n"
        "      total := total + a() + c() * 100;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectRan(runAot(source), 0, "-18600\n");
}

// ---- ROW 3: the receiver is REASSIGNED before the reference is invoked -----
//
// The capture outlives the receiver's own binding: the narrowed local is
// reassigned to null AFTER the capture is formed, and the reference is
// invoked afterwards. The receiver's payload is a runtime-managed `string`
// (§28.9), so the capture must OWN a copy of it (the #9442 machinery: its own
// +1 at the formation, discharged by the capture cell's env disposer) —
// otherwise the reassignment's release frees the payload under the reader.
//
// RED on the base (r30-c1 @ 12b455424): the capture held the carrier, so the
// read was of the carrier's bytes — a SEGV in `bz$M.Pt$Desc`. GREEN with the
// fix.
//
// The expected total: the payload is the shared 6-character string, read once
// per iteration ⇒ 200 × 6 = 1200.
BEZEL_TEST(bound_method_ref_nullable_receiver_9483,
           record_receiver_reassigned_after_the_capture_stays_alive_spec_27_6) {
    const std::string source =
        "module M; import System;\n"
        "public record Pt(Name: string, X: int)\n"
        "  public method Desc(): string => Name;\n"
        "end Pt;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var s := \"shared\";\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      var o: Pt? := new Pt(s, 1);\n"
        "      var f: () -> string := lambda() => \"none\";\n"
        "      if o <> null then\n"
        "        f := o.Desc;\n"
        "      end;\n"
        "      o := null;\n"
        "      total := total + f().Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectRan(runAot(source), 0, "1200\n");
}

// ---- ROW 4: the receiver's SCOPE ends before the reference is invoked -----
//
// The capture is formed inside a `do` block and invoked AFTER the block, so
// the receiver local's scope-end release fires while the captured copy is
// still live — the capture must own a copy of the payload (§28.9).
//
// RED on the base (r30-c1 @ 12b455424): the capture held the carrier, so the
// read was of the carrier's bytes — a SEGV in `bz$M.Shape$Size`. GREEN with
// the fix.
//
// The expected total: the choice's `Size` reads the payload's length, the
// shared 6-character string, once per iteration ⇒ 200 × 6 = 1200.
BEZEL_TEST(bound_method_ref_nullable_receiver_9483,
           choice_receiver_outliving_the_local_scope_stays_alive_spec_27_6) {
    const std::string source =
        "module M; import System;\n"
        "public choice Shape Circle(r: int), Named(n: string);\n"
        "  public method Size(): int => (case this of Named(n) => n.Length, "
        "Circle(r) => r);\n"
        "end Shape;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var s := \"shared\";\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      var f: () -> int := lambda() => -1;\n"
        "      do\n"
        "        var sh: Shape? := Shape.Named(s);\n"
        "        if sh <> null then\n"
        "          f := sh.Size;\n"
        "        end;\n"
        "      end;\n"
        "      total := total + f();\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectRan(runAot(source), 0, "1200\n");
}

// ---- ROW 5: the OTHER §7.4 null-test spelling -----------------------------
//
// §7.4 (v0.360) names both null-test spellings: "a null test in either
// spelling — `x <> null` or `x is not null`". The receiver is narrowed by
// `o is not null` here, so the capture must hold the receiver's VALUE on this
// spelling too.
//
// RED on the base (r30-c1 @ 12b455424): the capture held the carrier, so the
// read was of the carrier's bytes — a SEGV in `bz$M.Pt$Desc`. GREEN with the
// fix.
//
// The expected total: the shared 6-character payload, read once per iteration
// ⇒ 200 × 6 = 1200.
BEZEL_TEST(bound_method_ref_nullable_receiver_9483,
           record_receiver_narrowed_by_is_not_null_captures_the_value_spec_7_4) {
    const std::string source =
        "module M; import System;\n"
        "public record Pt(Name: string, X: int)\n"
        "  public method Desc(): string => Name;\n"
        "end Pt;\n"
        "public class Program\n"
        "  private static method Make(o: Pt?): () -> string\n"
        "    if o is not null then\n"
        "      var f: () -> string := o.Desc;\n"
        "      return f;\n"
        "    end;\n"
        "    return lambda() => \"none\";\n"
        "  end Make;\n"
        "  public static method Main()\n"
        "    var s := \"shared\";\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      var a := Make(new Pt(s, 1));\n"
        "      total := total + a().Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectRan(runAot(source), 0, "1200\n");
}

// ---- CONTROL: the UN-NARROWED nullable receiver is still rejected ---------
//
// GREEN on the base, GREEN with the fix: §7.4's gate rejects the un-narrowed
// spelling, and the fix must not change that verdict or its diagnostic. This
// is the suite's one boundary control — a corpus case cannot express a
// diagnostic TEXT.
//
// §7.4 (v0.360): "Member access, method calls, and indexing on a nullable
// value are compile errors unless the compiler has narrowed it to non-null".
BEZEL_TEST(bound_method_ref_nullable_receiver_9483,
           control_unnarrowed_nullable_receiver_is_rejected_spec_7_4) {
    const std::string source =
        "module M; import System;\n"
        "public record Pt(x: int, y: int)\n"
        "  public method Sum(): int => x + y;\n"
        "end Pt;\n"
        "public class Program\n"
        "  private static method Make(o: Pt?): () -> int\n"
        "    var f: () -> int := o.Sum;\n"
        "    return f;\n"
        "  end Make;\n"
        "  public static method Main()\n"
        "    var a := Make(new Pt(3, 4));\n"
        "    Console.WriteLine(a());\n"
        "  end Main;\n"
        "end Program;\n";
    const JitResult r = runAot(source);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "on a nullable value requires narrowing it to non-null first "
           "(\xC2\xA7""7.4)"));
}
