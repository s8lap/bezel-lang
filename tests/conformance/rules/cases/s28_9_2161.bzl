//! case: s28_9_2161
//! doc: spec
//! section: 28.9
//! title: a box a function value stores into a captured Array<IHx> outlives its boxing local
//! rule: Whatever the mechanism, a runtime-managed value is not reclaimed while any live location
//!   refers to it … whatever that location's declared type. … a box stored through a plain
//!   parameter into a field or a borrowing-collection slot … lives while that field or slot is live
//!   and refers to it, a local bound from a read of such a location keeps what it read, and no read
//!   through a live location meets a reclaimed value, in either disposal mode.
//! cites: 8.6, 28.3, 28.11
//! expect: run
//! output: 200
//!   1
//! issue: 9219
//! notes: The #9219 repro (proposal 0216 §1.2), graduated at v0.362. Flips to reject at proposal
//!   0212's stage 3: the lambda keeps its plain parameter, which §28.15's callee-side rule then
//!   rejects whatever the argument (0212 §8.15). The class half is s28_11_2163.
module Conf;

public interface IHx
  readonly property P: (IHx) -> int;
end IHx;

public record Rx: IHx
  public property P: (IHx) -> int => lambda(x: IHx) => 1;
  public constructor() end constructor;
end Rx;

public class Program
  public static method Main(): int
    var t := 0;
    var a := new Array<IHx>();
    for var i in 0 ..< 200 do
      var r := new Rx();
      var ih: IHx := r;
      var f: (IHx) -> int := lambda(x: IHx) => do a.Add(x); return 1; end;
      t := t + f(ih);
    end for;
    Console.WriteLine(a.Count);
    Console.WriteLine(a[0].P(a[0]));
    return 0;
  end Main;
end Program;
