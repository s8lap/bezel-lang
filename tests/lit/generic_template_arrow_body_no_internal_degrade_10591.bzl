// fix #10591 (§14.1, §3.6 rule 2, v0.361): the UNSPECIALIZED (erased)
// generic TEMPLATE's ARROW-BODY degrade must be SILENT.
//
// THE DEFECT.  A generic declaration is emitted TWICE: once per instantiation
// (the monomorphised body) and once UNSPECIALISED — the "template" — with
// its type parameters erased to the `int` (i32) placeholder (§11.8 leaves
// the realisation strategy open; the erased template is an implementation
// choice).  §14.1 puts every bound's members on `T`'s surface, so sema
// ADMITS an index read through a type parameter's indexer (`this.V[0]` on a
// `T where T: IBox`), and the LIVE specialisation lowers it correctly.
//
// Inside the TEMPLATE there is nothing to lower it to: the erased receiver
// is the placeholder, not an object pointer, so the index expression lowers
// to NOTHING and the enclosing value degrades to the zero/null fallback.
// At the ARROW-BODY position that became the internal diagnostic
//
//     internal: return-value expression failed to lower to a value
//     (degraded to a zero/null return value) — #2491
//
// on a program that is CORRECT — the specialisation prints `10` — so the
// diagnostic reported a lowering failure of DEAD CODE.
//
// WHY IT IS A DEFECT AND NOT NOISE.  #2491's note exists to expose a
// lowering failure that CAN MATTER (the degrade itself is silent); the dead
// template's failure cannot matter, because the template is never the call
// target: §3.6 rule 2 evaluates every generic requirement PER
// INSTANTIATION, at the instantiation site (§14.1 *Instantiation and its
// site*), and the instantiation is what the live call binds.  #10577
// established exactly this for the sibling RETURN-STATEMENT face
// (`return expr;`); this case pins the ARROW-BODY face
// (`method M(): int => expr;`), which is a SEPARATE emit site
// (src/codegen/LlvmBackend_Setup.cpp, `emitFunctionBody`'s arrow arm).
//
// ACCEPT-WITH-NO-DIAGNOSTIC: `bezelc -c` must exit zero (the program is
// legal) AND must NOT emit the #2491 internal warning.  The LIVE
// specialisation's own degrade keeps the warning — that is the sibling case
// this dir/: tests/lit/return_value_lowering_fallback_warns_2491.bzl.
//
// THE NEEDLES ARE THE WHOLE SENTENCES: the base compiler emits exactly this
// one sentence, so the row is RED without the fix, and pinning it in full
// means a REWORDING breaks the row instead of silently blinding it.
//
// The program is the issue's literal repro, verbatim.
//
// RUN: %bezelc -c -o %t.o %s
// RUN: %bezelc -c %s 2>&1 | FileCheck --check-prefix=NODIAG --allow-empty %s

module P; import System;
public interface IBox
  property [i: int]: int;
end IBox;
public class Holder: IBox
  private _v: int := 10;
  public constructor() end constructor;
  public property [i: int]: int
    get => _v + i;
    set => do _v := value; end;
  end;
end Holder;
public class Box<T> where T: IBox
  public V: T;
  public constructor(v: T) this.V := v; end constructor;
  public method Read(): int => this.V[0];
end Box;
public class Program
  public static method Main(): int
    var b := new Box<Holder>(new Holder());
    Console.WriteLine(b.Read());
    return 0;
  end Main;
end Program;

// NODIAG-NOT: internal: return-value expression failed to lower to a value (degraded to a zero/null return value) — #2491
// NODIAG-NOT: internal:
