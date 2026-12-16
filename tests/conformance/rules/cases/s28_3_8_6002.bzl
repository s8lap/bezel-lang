//! case: s28_3_8_6002
//! doc: spec
//! section: 28.3.8
//! title: a bound method reference over a plain parameter's instance invoked in the callee is admitted
//! rule: subject to the closure-escape rules above as if `obj` had been captured by an explicit lambda
//! cites: 27.6, 28.3
//! expect: run
//! stdout: 5
//! notes: Harvested from the #10510 review (rev-m181-m182, probe
//!   parameter_receiver_method_reference_invoked_in_scope). The parameter spelling of s28_3_8_6001: a plain
//!   parameter's source set is the caller's, which strictly encloses the callee, so a reference bound to a
//!   callee local and invoked there outlives nothing.
module Conf;
// trace: Main builds a Meter holding 5 and passes it to Probe's plain parameter m. Probe forms m.Read, binds it to a
// local and invokes it: Read returns this.reading = 5. Main prints 5. The lambda twin `lambda() => m.Read()` is
// admitted for a captured plain parameter bound to a callee local and invoked.

public class Meter
  public reading: int;

  public constructor(r: int)
    this.reading := r;
  end constructor;

  public method Read(): int => this.reading;
end Meter;

public class Program
  public static method Probe(m: Meter): int
    var f := m.Read;
    return f();
  end Probe;

  public static method Main()
    using var m := new Meter(5);
    Console.WriteLine(Probe(m));
  end Main;
end Program;
