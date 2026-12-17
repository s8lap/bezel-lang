//! case: s28_11_2162
//! doc: spec
//! section: 28.11
//! title: a local bound from an indexer read of a boxed element keeps the box after Clear()
//! rule: a local bound from a read of such a location keeps what it read, and no read through a live
//!   location meets a reclaimed value, in either disposal mode (§28.9 Held while referenced); Clear()
//!   releases the slot's hold, not the local's
//! cites: 8.6, 28.9
//! expect: run
//! stdout: 1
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
    var first := a[0];
    a.Clear();
    Console.WriteLine(first.V() + 1);
  end Main;
end Program;
