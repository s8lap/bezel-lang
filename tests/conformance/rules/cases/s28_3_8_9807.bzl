//! case: s28_3_8_9807
//! doc: spec
//! section: 28.3.8
//! title: a method reference over a value-shaped receiver stored in a property is admitted
//! rule: "a receiver of a value type that holds borrows, which formation captures by copy (§27.6), the sources of the
//!   borrows it carries" (§28.3.8, v0.361) — provenance clause 2, read with §27.6's capture-by-copy for value-shaped
//!   receivers; the record holds no borrow, so the reference carries the empty set.
//! cites: 28.3.8, 27.6, 28.3
//! expect: run
//! stdout: 5
module Conf;
// trace: §27.6 captures the instance of a value-shaped receiver — a record — by copy at formation, so the reference
// holds its own copy and borrows nothing. Provenance clause 2 counts a value-shaped receiver's contribution as the
// sources of the borrows it carries; this record carries none (its only component is an int), so the method reference's
// source set is empty. §28.3.8's sink rule admits a capture-free value at every function-typed holder, and a property
// slot assigned a function value is one whatever its declared type, so `Prop := r.Val;` is admitted. Read back, the
// value carries the empty set (provenance clause 5), so `h.Prop()` yields the record's own value, 5.
// MUTANT (measured on the tip f9e15ac58 with build/bezelc): the same program with a class-typed receiver `d` — captured
// by reference, whose source is disposed at the end of the scope — is REFUSED, rc=1, "a capture-bearing function value
// may not be stored in the property `Prop` — it carries the borrow of `d`". The mutant's observable
// differs from the case's (rc=0 and the line 5).
public record R
  public v: int;

  public constructor(x: int)
    v := x;
  end constructor;

  public method Val(): int => v;
end R;

public class H
  public property Prop: () -> int := lambda() => 0;

  public method M()
    var r := new R(5);
    Prop := r.Val;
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
