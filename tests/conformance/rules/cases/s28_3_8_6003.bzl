//! case: s28_3_8_6003
//! doc: spec
//! section: 28.3.8
//! title: a bound method reference over a local class instance returned from its method is rejected
//! rule: While its source set is non-empty, a function value may not be stored in a field, in any collection, in a
//!   property or indexer, or through an `out` or `ref` parameter, may not be returned from the enclosing method
//! cites: 27.6, 28.3, 28.9
//! expect: reject
//! diagnostic: returned
//! notes: Harvested from the #10510 review (rev-m181-m182; the fix's rejected sink, spelled as its lambda twin is).
//!   The accepting twin is s28_3_8_6001, which invokes the reference where it was formed instead of returning
//!   it.
module Conf;
// trace: m is a local owned by Make's scope. Provenance clause 2 gives the reference m.Read the source set of its
// receiver m, which is Make's scope, non-empty. The method's return slot is a function-typed holder, and the
// sink rule rejects a function value whose source set is non-empty there: a function value may not be returned
// from the enclosing method. Deletion test: replacing `return m.Read;` by `return lambda() => 0;` (capture-free)
// compiles.

public class Meter
  public reading: int;

  public constructor(r: int)
    this.reading := r;
  end constructor;

  public method Read(): int => this.reading;
end Meter;

public class Program
  public static method Make(): () -> int
    var m := new Meter(5);
    return m.Read;
  end Make;

  public static method Main()
    var f := Make();
    Console.WriteLine(f());
  end Main;
end Program;
