//! case: s28_9_2162
//! doc: spec
//! section: 28.9
//! title: a box stored from an interface-typed local into an outer Array<IHx> outlives the local
//! rule: Whatever the mechanism, a runtime-managed value is not reclaimed while any live location
//!   refers to it … whatever that location's declared type. … a box stored through a plain
//!   parameter into a field or a borrowing-collection slot … lives while that field or slot is live
//!   and refers to it, a local bound from a read of such a location keeps what it read, and no read
//!   through a live location meets a reclaimed value, in either disposal mode.
//! cites: 8.6, 28.3, 28.11
//! expect: run
//! stdout: 19900
//! issue: 9219
module Conf;

public interface IHx
  method V(): int;
end IHx;

public record Rx(N: int): IHx
  public method V(): int => N;
end Rx;

public class Program
  public static method Main()
    var a := new Array<IHx>();
    for var i in 0..<200 do
      var ih: IHx := new Rx(i);
      a.Add(ih);
    end for;
    var sum := 0;
    for var e in a do
      sum += e.V();
    end for;
    Console.WriteLine(sum);
  end Main;
end Program;
