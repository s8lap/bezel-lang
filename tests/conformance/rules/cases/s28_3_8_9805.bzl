//! case: s28_3_8_9805
//! doc: spec
//! section: 28.3.8
//! title: a static method reference stored in a property is admitted and stays callable
//! rule: "a static method reference carries the empty set" (§28.3.8, v0.361) — provenance clause 2, which §28.3.8's
//!   sink rule applies at every function-typed holder.
//! cites: 28.3.8, 27.6, 27.7
//! expect: run
//! stdout: 7
module Conf;
// trace: Provenance clause 2 reads a function value's source set off the form the flow analysis traces it to, and a
// static method reference carries the empty set — it binds no receiver, so there is no source to carry. §28.3.8's sink
// rule admits a capture-free value at every function-typed holder, and a property slot assigned a function value is such
// a holder whatever its declared type, so `Prop := H.StaticVal;` is admitted. Read back from the property, the value
// carries the empty set (provenance clause 5), so `h.Prop()` invokes the static method and yields 7.
// MUTANT (measured on the tip f9e15ac58 with build/bezelc): the same program with a bound instance method reference
// over an owned class local — `Prop := d.Val;` — is REFUSED, rc=1, "a capture-bearing function value may not be stored
// in the property `Prop` — it carries the borrow of `d`". The mutant's observable differs from the
// case's (rc=0 and the line 7).
public class H
  public property Prop: () -> int := lambda() => 0;

  public method M()
    Prop := H.StaticVal;
  end M;

  public static method StaticVal(): int => 7;
end H;

public class Program
  public static method Main(): int
    var h := new H();
    h.M();
    Console.WriteLine(h.Prop());
    return 0;
  end Main;
end Program;
