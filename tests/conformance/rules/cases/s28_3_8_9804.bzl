//! case: s28_3_8_9804
//! doc: spec
//! section: 28.3.8
//! title: a closure over a scope-bound owned local carried through a local into a property is rejected
//! rule: "a store of a function value admits a capture-free value and rejects one whose source set is non-empty" (§28.3.8,
//!   v0.361) — the sink rule, which §28.3.8's *Function-typed holders* bullet applies "judged at the site, whatever form
//!   the member is declared in".
//! cites: 28.3.8, 28.3, 27.5
//! expect: reject
//! diagnostic: may not be stored in the property
//! notes: Harvested from the #10681 review (r46-rev-10681, probe 05_prop_local_carrying_closure.bzl). The accepting twin
//!   s28_3_8_9803 is the same program with a capture-free closure.
module Conf;
// trace: The closure is formed over the owned local `d` and bound to a function-typed local `g`; provenance clause 1
// counts a captured owned local's enclosing scope as a source, so the value's source set is non-empty. §28.3.8's sink
// rule rejects a function value whose source set is non-empty at every function-typed holder, and a property slot
// assigned a function value is such a holder whatever its declared type — the store `Prop := g;` is refused. The
// local path does not launder the set: the value that reaches the holder is the value that carried it.
// MUTANT (measured on the tip f9e15ac58 with build/bezelc): the accepting twin s28_3_8_9803 — the same program with
// `var g := lambda() => 42;` — is ADMITTED, rc=0, and prints 42; the mutant's observable differs from the case's refusal.
public class D
  public v: int;

  public constructor(x: int)
    v := x;
  end constructor;

  public method Val(): int => v;
end D;

public class H
  public property Prop: () -> int := lambda() => 0;

  public method M()
    var d := new D(5);
    var g := lambda() => d.Val();
    Prop := g;
  end M;
end H;

public class Program
  public static method Main(): int
    var h := new H();
    h.M();
    return 0;
  end Main;
end Program;
