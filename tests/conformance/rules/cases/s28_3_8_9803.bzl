//! case: s28_3_8_9803
//! doc: spec
//! section: 28.3.8
//! title: a capture-free closure carried through a local into a property is admitted
//! rule: "A capture-free function value is admitted at each of those positions" (§28.3.8, v0.361) — the sink rule's
//!   admission clause, which judges the value where it is stored.
//! cites: 28.3.8, 28.3, 27.5
//! expect: run
//! stdout: 42
module Conf;
// trace: The closure is formed first and bound to a function-typed local `g`; the local is where the sink rule's
// comparison happens, and the value that reaches the holder is the same value — a capture-free lambda literal, whose
// source set is empty (provenance clause 1) — so the store into the property is admitted by §28.3.8's sink rule. A
// function value read back from a holder carries the empty set (provenance clause 5), so `h.Prop()` invokes it and
// yields 42.
// MUTANT (measured on the tip f9e15ac58 with build/bezelc): the same program with the local holding a closure over a
// scope-bound owned local `d` — `var g := lambda() => d.Val(); Prop := g;` — is REFUSED, rc=1, "a capture-bearing
// function value may not be stored in the property `Prop` — it carries the borrow of `d`". The
// mutant's observable differs from the case's (rc=0 and the line 42).
public class H
  public property Prop: () -> int := lambda() => 0;

  public method M()
    var g := lambda() => 42;
    Prop := g;
  end M;
end H;

public class Program
  public static method Main(): int
    var h := new H();
    h.M();
    Console.WriteLine(h.Prop());
    return 0;
  end Main;
end Program;
