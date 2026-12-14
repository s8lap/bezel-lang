//! case: s28_3_8_9801
//! doc: spec
//! section: 28.3.8
//! title: a capture-free closure stored in a property is admitted and stays callable
//! rule: "A capture-free function value is admitted at each of those positions" (§28.3.8, v0.361) — the sink rule's
//!   admission clause: at every function-typed holder, a store of a function value admits a capture-free value.
//! cites: 28.3.8, 28.3, 27.7
//! expect: run
//! stdout: 42
module Conf;
// trace: §28.3.8's *Function-typed holders* bullet makes "a property or indexer slot assigned a function value, whatever
// its declared type" a function-typed holder, and the sink rule admits a capture-free value at each of those positions.
// The lambda literal `lambda() => 42` captures nothing, so its source set is empty (provenance clause 1), and the store
// `Prop := lambda() => 42;` is admitted. A function value read back from a holder carries the empty set (provenance
// clause 5), so `h.Prop()` invokes the stored lambda and yields 42 — the line the program prints.
// MUTANT (measured on the tip f9e15ac58 with build/bezelc): the same program with the closure capturing a scope-bound
// owned local `d` — `Prop := lambda() => d.Val();` — is REFUSED, rc=1, "a capture-bearing function value may not be
// stored in the property `Prop` — it captures `d`, an owned scope-bound local". The mutant's observable
// (a refused compile) differs from the case's (rc=0 and the line 42).
public class H
  public property Prop: () -> int := lambda() => 0;

  public method M()
    Prop := lambda() => 42;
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
