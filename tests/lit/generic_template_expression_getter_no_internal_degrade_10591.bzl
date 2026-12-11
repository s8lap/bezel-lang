// fix #10591 (§14.1, §3.6 rule 2, v0.361): the UNSPECIALIZED (erased)
// generic TEMPLATE's EXPRESSION-GETTER degrade must be SILENT.
//
// THE DEFECT.  The sibling case in this dir/
// (generic_template_arrow_body_no_internal_degrade_10591.bzl) pins the
// ARROW-BODY face of the dead template's degrade — `method M(): int =>
// expr;`.  This case pins the SECOND face #10591 names: the EXPRESSION-
// BODIED property getter, `get => expr;`.
//
// It is a SEPARATE emit site, and it needed a SEPARATE predicate.  A getter
// body does NOT go through `emitFunctionBody`, so the flag #10577's gate
// reads (`emittingGenericTemplateBody_`) is never raised on that path
// (MEASURED: FALSE at the report site).  The getter's own body bypasses
// `emitReturn` as well — it calls `CreateRet` directly — so it carries its
// OWN copy of the #2491 note.
//
// WHY IT IS THE SAME DEFECT.  The generic class's accessor body is written
// against the ABSTRACT type parameter: `this.V[0]` on a bare `T` has no
// indexer to lower to, so the TEMPLATE's getter value ALWAYS degrades to
// the zero/null fallback — while the PER-INSTANTIATION accessor (the
// specialised one, `buildSpecializedAccessorFn`) lowers the same expression
// correctly and is what the live call binds.  §3.6 rule 2 evaluates every
// generic requirement PER INSTANTIATION, at the instantiation site (§14.1
// *Instantiation and its site*), so what the ABSTRACT body fails to lower
// says nothing about any instantiation's result, while #2491's diagnostic
// exists precisely to expose a lowering failure that CAN MATTER.
//
// ACCEPT-WITH-NO-DIAGNOSTIC: `bezelc -c` must exit zero (the program is
// legal) AND must NOT emit the #2491 internal warning.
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
  public property First: int
    get => this.V[0];
  end First;
end Box;
public class Program
  public static method Main(): int
    var b := new Box<Holder>(new Holder());
    Console.WriteLine(b.First);
    return 0;
  end Main;
end Program;

// NODIAG-NOT: internal: return-value expression failed to lower to a value (degraded to a zero/null return value) — #2491
// NODIAG-NOT: internal:
