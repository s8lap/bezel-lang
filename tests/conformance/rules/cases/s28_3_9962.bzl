//! case: s28_3_9962
//! doc: spec
//! section: 28.3
//! title: a call of an interface-declared instance method returning IOrderedEnumerable is a receiver borrow
//! rule: Borrow, source = the receiver.
//! cites: 28.3
//! expect: run
//! output: 0
//! notes: Harvested from the #9801 review (r43-rev-c250-9801, probe p1_iface). IOrderedEnumerable<int> is
//!   outside the iterable head set (row 2), so an unmarked instance method returning it falls under
//!   row 4: the call result is a borrow whose source is the receiver, never an owned temporary, so
//!   the call-statement end must not dispose it and the stored ordered query stays valid. Trace:
//!   interface-typed receiver ih.Ord(); First() = 25, Count() = 4, 200 iterations, bad stays 0. Each
//!   of the 200 iterations checks every value, so the single printed line is 0 when every read is
//!   correct. On the base compiler the temporary was freed and the read was a use after free.
module Conf;
public interface IHold
  method Ord(): IOrderedEnumerable<int>;
end IHold;
public class H: IHold
  private owned _a: Array<int>;
  private owned _ord: IOrderedEnumerable<int>;
  public constructor()
    _a := [12, 25, 21, 18];
    _ord := _a.OrderByDescending(lambda(x) => x / 10);
  end constructor;
  public method Ord(): IOrderedEnumerable<int> => _ord;
end H;
public static class Program
  public static method Main(): int
    var bad := 0;
    for var i in 0..<200 do
      using var h := new H();
      var ih: IHold := h;
      if ih.Ord().First() <> 25 then bad += 1; end if;
      if ih.Ord().Count() <> 4 then bad += 1; end if;
    end for;
    Console.WriteLine(bad);
    return 0;
  end Main;
end Program;
