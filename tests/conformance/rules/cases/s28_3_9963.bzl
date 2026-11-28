//! case: s28_3_9963
//! doc: spec
//! section: 28.3
//! title: a call of a generic class's instance method returning IOrderedEnumerable<T> is a receiver borrow
//! rule: Borrow, source = the receiver.
//! cites: 28.3
//! expect: run
//! output: 0
//! notes: Harvested from the #9801 review (r43-rev-c250-9801, probe p2_genclass). IOrderedEnumerable<int>
//!   is outside the iterable head set (row 2), so an unmarked instance method returning it falls
//!   under row 4: the call result is a borrow whose source is the receiver, never an owned temporary,
//!   so the call-statement end must not dispose it and the stored ordered query stays valid. Trace:
//!   Box<int> over [5,3,9,1] ordered by constant key 0 (stable): First() = 5, Count() = 4, bad stays
//!   0. Each of the 200 iterations checks every value, so the single printed line is 0 when every
//!   read is correct. On the base compiler the temporary was freed and the read was a use after free.
module Conf;
public class Box<T>
  private owned _a: Array<T>;
  private owned _ord: IOrderedEnumerable<T>;
  public constructor(a: owned Array<T>)
    _a := a;
    _ord := _a.OrderBy(lambda(x) => 0);
  end constructor;
  public method Ord(): IOrderedEnumerable<T> => _ord;
end Box;
public static class Program
  public static method Main(): int
    var bad := 0;
    for var i in 0..<200 do
      using var b := new Box<int>([5, 3, 9, 1]);
      if b.Ord().First() <> 5 then bad += 1; end if;
      if b.Ord().Count() <> 4 then bad += 1; end if;
    end for;
    Console.WriteLine(bad);
    return 0;
  end Main;
end Program;
