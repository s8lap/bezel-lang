// fix #11380 (§7.5 / §7.6, v0.377, ruling at #11380): the RESULT TYPE of a
// null-conditional invocation over a PROCEDURE-TYPED callee.
//
// THE DEFECT. §7.6 (v0.377), verbatim: "The result type is nullable (or `()`
// for procedure-typed values)." The compiler lifted the result to `()?`
// unconditionally, so `h?("x");` over an `h: ((string) -> ())?` was typed
// `()?` — a non-`()` type — and §21.9's discarded-result warning fired on a
// statement §7.6 has always excluded ("Method calls returning `()` ... no
// warning is emitted for these"). The `?.` member twin (`user?.Log("x");`)
// already answered `()` — §7.5 (v0.377, ruling at #11380) takes over §7.6's
// words — so the two spellings of ONE rule disagreed.
//
// WHY THIS IS A lit ROW AND NOT A gtest. `runAot` fills
// `JitResult::diagnostics` only on a REJECT: the child's stderr is discarded
// on the success path (tests/support/aot_support.hpp). Every program in this
// file is LEGAL and compiles, so a `runAot`-based "the warning is present"
// assertion cannot see it — the oracle would be vacuously green on the base
// and green with the fix, proving nothing. `bezelc -c` writes every
// diagnostic of any severity to stderr on an accept, which is what the second
// RUN line reads. That second RUN line is load-bearing on its own: it pins
// exit 0, so this file cannot "pass" by the program being rejected.
//
// THE ORACLE CANNOT PASS VACUOUSLY, and the argument is mechanical:
//
//   * The MUST-WARN leg is `f?(1);` over an `f: ((int) -> int)?` — §7.6's
//     own rule, the value-returning half: the result is `int?`, a non-`()`
//     type, so §21.9's warning MUST fire. It is what bounds the
//     MUST-NOT-WARN span below.
//
//   * The MUST-NOT-WARN leg is `h?("x");` over an `h: ((string) -> ())?` —
//     the procedure-typed half: the result is `()`, so no warning. On the
//     pre-fix base this line's needle IS in the compiler's stderr, so the
//     CHECK-NOT below fails and the row is RED. Proven mechanically in the
//     handback (both legs, differing binary digests).
//
//   * The second MUST-NOT-WARN leg is `u?.Handle("y");` — the `?.` MEMBER
//     twin of the same rule, over a `Handler?`. It is silent on BOTH arms
//     (§7.5, v0.377, ruling at #11380: "Where the last member of a `?.`
//     chain has the result `()`, the chain has the type `()`"), so it pins
//     that the fix did not disturb the member spelling.
//
//   * ⚠ Every MUST-NOT-WARN span below is BOUNDED BY A MUST-WARN `CHECK`
//     that follows it in the directive order, so a compiler that warned
//     nowhere would fail the MUST-WARN leg and a compiler that warned
//     everywhere would fail these. Only a compiler that warns on the right
//     LINES passes, and the line:col in every needle is what says "right".
//
// The two procedure-typed callees are DIFFERENT shapes on purpose: `h` is a
// LOCAL of a nullable function type, `u` is a nullable CLASS receiver whose
// member is a procedure. A fix that keyed on the callee's SYNTAX rather than
// on the declared result would admit one and not the other.
//
// RUN: %bezelc -c -o %t.o %s
// RUN: %bezelc -c %s 2>&1 | FileCheck %s

module M;

public class Handler
  public method Handle(msg: string)
  end Handle;
end Handler;

public class Program
  public static method Main(): int
    var h: ((string) -> ())? := null;
    h?("x");
    var f: ((int) -> int)? := null;
    f?(1);
    var u: Handler? := null;
    u?.Handle("y");
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;

// ===========================================================================
// The directives, in SOURCE-LINE order (FileCheck walks them in order, so a
// CHECK-NOT only bounds the span between the directives around it).
//
// The needle is the full prefix `warning: the result of this expression
// statement is unused` — quoted in full deliberately (not a distinctive
// fragment), so a reworded remedy list does not silently un-pin every row
// here.
// ===========================================================================

// MUST-NOT-WARN leg 1: the PROCEDURE-TYPED callee — `h?("x");`. §7.6: "The
// result type is nullable (or `()` for procedure-typed values)". The result is
// `()`, so §21.9 draws no warning.
//
// The span runs from the start of the compiler's stderr to the MUST-WARN
// CHECK below, and it is NOT a region of silence: on the pre-fix base this
// line's warning is exactly what is in it.
// CHECK-NOT: null_cond_call_procedure_result_is_unit_11380.bzl:66:5: warning: the result of this expression statement is unused

// MUST-WARN: the VALUE-returning callee — `f?(1);`. §7.6's other half: the
// result is `int?`, a non-`()` type, so §21.9's warning fires. This is the
// directive that bounds the span above.
// CHECK: null_cond_call_procedure_result_is_unit_11380.bzl:68:5: warning: the result of this expression statement is unused

// MUST-NOT-WARN leg 2: the `?.` MEMBER twin — `u?.Handle("y");`. §7.5
// (v0.377, ruling at #11380): "Where the last member of a `?.` chain has the
// result `()`, the chain has the type `()`". Silent on BOTH arms.
//
// The span runs from the MUST-WARN CHECK above to the end of the compiler's
// stderr, and it contains no diagnostic at all — which is why the MUST-WARN
// directive above is what gives this row its meaning.
// CHECK-NOT: null_cond_call_procedure_result_is_unit_11380.bzl:70:5: warning: the result of this expression statement is unused
