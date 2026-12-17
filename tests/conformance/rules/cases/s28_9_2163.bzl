//! case: s28_9_2163
//! doc: spec
//! section: 28.9
//! title: a box stored into a plain IHx? property of a longer-lived holder outlives its local
//! rule: Whatever the mechanism, a runtime-managed value is not reclaimed while any live location
//!   refers to it … whatever that location's declared type. … a box stored through a plain
//!   parameter into a field or a borrowing-collection slot … lives while that field or slot is live
//!   and refers to it, a local bound from a read of such a location keeps what it read, and no read
//!   through a live location meets a reclaimed value, in either disposal mode.
//! cites: 8.6, 28.3
//! expect: run
//! stdout: 199
//! issue: 9219
module Conf;

public interface IHx
  method V(): int;
end IHx;

public record Rx(N: int): IHx
  public method V(): int => N;
end Rx;

public class Holder
  public property Keep: IHx?;
  public constructor()
    Keep := null;
  end constructor;
end Holder;

public class Program
  public static method Main()
    using var h := new Holder();
    for var i in 0..<200 do
      var ih: IHx := new Rx(i);
      h.Keep := ih;
    end for;
    Console.WriteLine(h.Keep!.V());
  end Main;
end Program;
