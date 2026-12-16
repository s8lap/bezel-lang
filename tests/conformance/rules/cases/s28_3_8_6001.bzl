//! case: s28_3_8_6001
//! doc: spec
//! section: 28.3.8
//! title: a bound method reference over a local class instance invoked in its own method is admitted
//! rule: subject to the closure-escape rules above as if `obj` had been captured by an explicit lambda
//! cites: 27.6, 28.3, 28.9
//! expect: run
//! stdout: 5
//! notes: Harvested from the #10510 review (rev-m181-m182, probe local_method_reference_never_leaves_its_method). The
//!   admitting twin of s28_3_8_6003 and s28_3_8_6004: the method reference's source set is the local's own
//!   scope, and a function value bound to a local in that same scope and invoked there outlives nothing.
module Conf;
// trace: Probe builds a Meter holding 5, forms m.Read (the receiver is captured by reference at formation, 27.6), binds
// it to a local of the same scope and invokes it: Read returns this.reading = 5. Main prints 5. The lambda twin
// `lambda() => m.Read()` bound to a local in that scope and invoked is admitted by the closure bullet (a closure
// may be bound to a local whose scope does not strictly enclose any source's scope, and may be immediately
// invoked), and the method reference is that rule with m as the captured binding.

public class Meter
  public reading: int;

  public constructor(r: int)
    this.reading := r;
  end constructor;

  public method Read(): int => this.reading;
end Meter;

public class Program
  public static method Probe(): int
    var m := new Meter(5);
    var f := m.Read;
    return f();
  end Probe;

  public static method Main()
    Console.WriteLine(Probe());
  end Main;
end Program;
