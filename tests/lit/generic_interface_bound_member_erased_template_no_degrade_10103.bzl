// fix #10103 (§14.2 / §11.8 / §22.6, v0.361): the OPEN (erased,
// unspecialised) generic body of a member call through an INTERFACE-bound
// type parameter must LOWER THE CALL TO A VALUE — it must not degrade.
//
// THE DEFECT.  A generic declaration is emitted TWICE: once per
// instantiation (the monomorphised body) and once UNSPECIALISED — the
// "template" — with its type parameters erased to the `int` (i32)
// placeholder (§11.8 leaves the realisation strategy open; the erased
// template is an implementation choice).  §14.2 admits a RECORD for an
// interface bound, and a record arrives BY VALUE where a class arrives as a
// pointer, so there is no single uniform erased representation — the
// interface-bound shape is the one the #6870 reference erasure deliberately
// leaves OPEN.  So inside the template a `T`-typed RECEIVER is an i32, the
// interface dispatch has nothing to dispatch on, issue #484's
// non-pointer-receiver guard in `emitMethodCall` refuses the call, and the
// enclosing expression does not lower.  At a RETURN-VALUE position that
// became the internal diagnostic
//
//     internal: return-value expression failed to lower to a value
//     (degraded to a zero/null return value) — #2491
//
// and at a CALL-ARGUMENT position the internal ERROR
//
//     internal: lowerExpr returned null for call argument in
//     buildOrderedArgs — #1386
//
// — so a legal program was REFUSED TO COMPILE.  Both are compiler defects
// (Appendix C): the open body is well formed — §14.2 puts every bound's
// members on `T`'s surface and §22.6 resolves the overload over that set —
// and the backend must lower it.
//
// WHY A LIT TEST AND NOT A gtest ROW.  The VALUE the program prints is the
// SPECIALISED body's, and it is the same before and after the fix (the
// specialised body was always correct).  What differs is the `internal: …`
// line on the OPEN body — and `runAot`'s harness
// (tests/support/aot_support.hpp) discards the compiler's stderr on a
// SUCCESSFUL compile, so no gtest row can see it.  A lit test drives the
// real `bezelc` CLI and inspects the raw stderr regardless of outcome, so it
// is the correct — and only — mechanical oracle for this half of the fix.
// Modeled directly on tests/lit/isreadonly_interface_receiver_no_degrade_7017.bzl
// (the same "the value is identical either way, only the diagnostic
// differs" situation) and on tests/lit/return_value_lowering_fallback_silent_success_2491.bzl
// (the #2491 family's own negative control).
//
// ACCEPT-WITH-NO-DIAGNOSTIC: `bezelc -c` must exit zero (the program is
// legal both before and after this fix) AND must NOT emit the #2491
// internal warning (pre-fix it did; post-fix the open body lowers the bound
// call to a value, so the fallback path is never reached).
//
// THE NEEDLES ARE THE WHOLE SENTENCES (the #7017 row's fix-forward): the
// base compiler emits exactly these two sentences, so the row is RED without
// the fix, and pinning them in full means a REWORDING breaks the row
// instead of silently blinding it.
//
// The program is the issue's literal repro, verbatim.
//
// RUN: %bezelc -c -o %t.o %s
// RUN: %bezelc -c %s 2>&1 | FileCheck --check-prefix=NODIAG --allow-empty %s

module M;
public interface IA
  method Get(n: int): int;
  method Get(n: long): long;
end IA;

public interface IB
  method Get(s: string): string;
  method Get(b: bool): bool;
end IB;

public class Impl: IA, IB
  public method Get(n: int): int
    return n + 1;
  end Get;
  public method Get(n: long): long
    return n + 100;
  end Get;
  public method Get(s: string): string
    return s + "!";
  end Get;
  public method Get(b: bool): bool
    return not b;
  end Get;
end Impl;

public class Prog
  public static method D<T>(e: T): string where T: IB, IA
    return e.Get("x") + e.Get(1).ToString() + e.Get(1L).ToString() + e.Get(true).ToString();
  end D;
  public static method Main()
    using var a := new Impl();
    Console.WriteLine(D<Impl>(a));
  end Main;
end Prog;

// NODIAG-NOT: internal: return-value expression failed to lower to a value (degraded to a zero/null return value) — #2491
// NODIAG-NOT: internal: lowerExpr returned null for call argument in buildOrderedArgs — #1386
// NODIAG-NOT: internal:
