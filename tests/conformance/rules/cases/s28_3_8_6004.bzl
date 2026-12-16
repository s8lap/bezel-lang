//! case: s28_3_8_6004
//! doc: spec
//! section: 28.3.8
//! title: a bound method reference over a local class instance stored in a record component is rejected
//! rule: A function-typed holder is a field (a `scoped` field excepted), a record component, a choice case's payload
//!   field
//! cites: 27.6, 28.3, 9.7
//! expect: reject
//! diagnostic: may not be stored in the record component
//! notes: Harvested from the #10510 review (rev-m181-m182; this is the issue's own repro shape: the reference stored
//!   in a record's function-typed component). The accepting twin is s28_3_8_6005, which stores a static method
//!   reference, whose source set is empty.
module Conf;
// trace: m is an owned local of Build's scope and Build returns the record. Provenance clause 2 gives the reference
// m.Read the source set of its receiver m (Build's scope, non-empty), exactly as the closure bullet gives
// lambda() => m.Read(). A record component of function type is a function-typed holder, and the sink rule admits
// only a capture-free function value there. So `new Handler(m.Read)` is refused. Deletion test: s28_3_8_6005
// stores Util.Answer, a static reference with the empty set, and compiles.

public class Meter
  public reading: int;

  public constructor(r: int)
    this.reading := r;
  end constructor;

  public method Read(): int => this.reading;
end Meter;

public record Handler(Run: () -> int);

public class Program
  public static method Build(): Handler
    var m := new Meter(5);
    var h := new Handler(m.Read);
    return h;
  end Build;

  public static method Main()
    var h := Build();
    var run := h.Run;
    Console.WriteLine(run());
  end Main;
end Program;
