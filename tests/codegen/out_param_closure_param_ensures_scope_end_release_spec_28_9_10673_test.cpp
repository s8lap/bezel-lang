// Regression tests for #10673: a member whose `ensures` clause does NOT read
// its function-typed parameter still gave the frame's reference to the value
// the parameter's slot holds — so the value the callee left in an `out` slot
// (and the replacement closure an assignment installed) leaked once per call.
//
// THE RULE.
//
//   §28.9 (v0.361), "Runtime-managed types": the function value's closure
//   object is runtime-managed — "the type's lifetime is managed by the
//   runtime without user involvement" — and the reference that keeps it alive
//   is discharged exactly once, by the holder that lets go of it.
//
//   §28.3 (v0.361), "Function-typed holders": a location reached through a
//   `ref` or `out` parameter is one of the holders of a function value, so
//   the value the CALLEE leaves in such a slot is the CALLER's recipient's to
//   give back.
//
//   The COMPILER (v0.361) runs a member's `ensures` epilogue AFTER the body's
//   scope-end disposals — spec §22.16's normal-return-edge row and Appendix
//   C.15 put it BEFORE, which is an observable divergence held as an open
//   spec-question. That ordering is why the scope-end release of a
//   function-typed parameter's FINAL value was gated OFF for a member that
//   carries an `ensures` clause AT ALL (#8764's conservative gate, #8858) —
//   the clause might read the parameter after the release.
//
// THE DEFECT. The gate is PER MEMBER; the requirement is PER PARAMETER. A
// clause that reads none of the parameters cannot read the one whose value
// the frame released, so the release must stand. The gate's refusal left the
// frame's +1 on the slot's final value unreleased, and the value leaked once
// per call.
//
// MEASURED on the base (r30-c1 @ 5ab6195481ae79339436104d7a62435a8e2f48c3),
// the issue's own program, 200 iterations, `bezelc --sanitize=address`:
//
//   SUMMARY: AddressSanitizer: 15200 byte(s) leaked in 600 allocation(s).
//
// — the closure the callee left in the `out` slot (12800 B / 200) plus its two
// capture cells (1600 B / 200 and 800 B / 200), once per iteration. The
// caller's own closure is NOT among them.
//
// The issue's literal program (a parameter that is ONLY handed to the `out`
// argument, never assigned) additionally hits #10425's use-after-free on this
// base — the callee's release-old gives back the CALLER's own reference — so
// that shape is not a row here; it is a corpus candidate.
//
// ORACLE. `runAotChecked` (the CHECKED oracle: generated-code AddressSanitizer
// AND LeakSanitizer), so a leak fails the row. The rows loop 200 times, so
// the leak cannot hide under the sanitizer's noise.
//
// per §22.16, §28.3, §28.9 (v0.361)

#include <string>

#include "support/aot_support.hpp"   // runAotChecked / runAotCheckedLenient
#include "test_harness.hpp"

using bezel::test::runAotChecked;
using bezel::test::runAotCheckedLenient;

namespace {
// The program's stdout when it compiled, ran to exit code 0 and no sanitizer
// (ASan or LSan) fired; a marker otherwise, so a leak (which the checked
// harness reports as a sanitizer firing) can never compare equal to an
// expectation.
std::string runCheckedOut(const std::string& prog) {
    auto r = runAotChecked(prog);
    if (!r.ran) return "<did-not-run>";
    if (r.exitCode != 0) return "<exit " + std::to_string(r.exitCode) + ">";
    return r.stdoutText;
}
// Generated-code ASan ON, LeakSanitizer OFF: for the row whose leak is
// UNRELATED to this fix and pre-exists on both arms (the `ensures` clause
// READS the parameter, so the release must stay declined — see that row's own
// comment). A use-after-free, a double-free or the runtime's over-release
// abort still fails the row.
std::string runLenientOut(const std::string& prog) {
    auto r = runAotCheckedLenient(prog);
    if (!r.ran) return "<did-not-run>";
    if (r.exitCode != 0) return "<exit " + std::to_string(r.exitCode) + ">";
    return r.stdoutText;
}
}  // namespace

// THE OUT-ARGUMENT TRIGGER (the issue's own twin program — the issue's
// literal program additionally trips #10425's use-after-free on this base, so
// the twin is the measurable form of the same defect): the member's `ensures`
// clause reads only `result`, and the parameter's slot ends up holding the
// closure the callee left in the `out` slot.
//
// Pre-fix: "15200 byte(s) leaked in 600 allocation(s)" over the 200
// iterations; with the fix: clean, "20700" (the sum of the 200 captured
// values 0..199, plus the caller's own closure's 4, 200 times).
BEZEL_TEST(out_param_closure_param_ensures_scope_end_release_10673,
           out_argument_value_released_at_scope_end_spec_28_9) {
    BEZEL_EXPECT_EQ(runCheckedOut(R"BZL(
module T;
import System;
public class Program
  public static method Mk(n: int): () -> int return lambda() => n; end Mk;
  public static method Set(out g: (() -> int)?, n: int) g := Mk(n); end Set;
  public static method UseP(f: (() -> int)?, n: int): int
    ensures(result >= 0)

    f := Mk(1);
    Set(out f, n);
    return f!();
  end UseP;
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      var k := Mk(4);
      total := total + UseP(k, i) + k();
    end for;
    Console.Write(total); return 0;
  end Main;
end Program;
)BZL"),
                     "20700");
}

// THE SAME GATE WITHOUT THE OUT ARGUMENT: the parameter is only ASSIGNED, so
// the slot's final value is the replacement closure the body installed — the
// #8764 shape, with the `ensures` clause that used to switch the scope-end
// release off.
//
// Pre-fix: the replacement closure (and its capture cells) leaked once per
// call; with the fix: clean, "450" (50 iterations of 9).
BEZEL_TEST(out_param_closure_param_ensures_scope_end_release_10673,
           assigned_replacement_released_at_scope_end_spec_28_9) {
    BEZEL_EXPECT_EQ(runCheckedOut(R"BZL(
module T;
public class H
  public v: int;
  public method Run(f: () -> int)
    ensures(v >= 0)

    f := lambda() => 9;
    v := f();
  end;
end;
public static class Program
  public static method Main(args: Array<string>): int
    var i := 0; var tot := 0;
    using var h := new H();
    while i < 50 do h.Run(lambda() => 2); tot := tot + h.v; i := i + 1; end;
    Console.Write(tot);
    return 0;
  end;
end;
)BZL"),
                     "450");
}

// THE BOUNDARY CONTROL (green on the base AND with the fix; red under a
// plausible WRONG fix — see the commit body): the `ensures` clause READS the
// parameter, so the scope-end release must STAY declined — §22.16's epilogue
// runs after the body's scope-end disposals, and the clause reads the very
// value the release would have freed.
//
// The clause's read is `f as Object`: §22.15 makes a contract clause a PURE
// body, so it may not INVOKE the closure (`ensures(f() >= 0)` is refused at
// compile time), but a conversion reads the function value's own heap
// representation (§8.1) — `bz_fnval_as_object` reads the closure cell's first
// word. So the epilogue's read of a FREED closure is a heap-use-after-free,
// which is exactly what a wrong fix would produce.
//
// A wrong fix that arms the release for a member with an `ensures` clause
// UNCONDITIONALLY frees the slot's final value before the epilogue runs, and
// this row's epilogue then reads freed memory — the row fails (generated-code
// ASan is ON here).
//
// The row runs with LeakSanitizer OFF (runAotCheckedLenient) because the
// leak it pins is the pre-existing one of the declined release: it is present
// on BOTH arms and is exactly what the boundary decides.
BEZEL_TEST(out_param_closure_param_ensures_scope_end_release_10673,
           control_ensures_reading_parameter_keeps_value_alive_spec_22_16) {
    BEZEL_EXPECT_EQ(runLenientOut(R"BZL(
module T;
import System;
public class Program
  public static method Mk(n: int): () -> int return lambda() => n; end Mk;
  public static method Set(out g: (() -> int)?, n: int) g := Mk(n); end Set;
  public static method UseP(f: (() -> int)?, n: int): int
    ensures(f as Object <> null)

    f := Mk(1);
    Set(out f, n);
    return f!();
  end UseP;
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      var k := Mk(4);
      total := total + UseP(k, i) + k();
    end for;
    Console.Write(total); return 0;
  end Main;
end Program;
)BZL"),
                     "20700");
}
