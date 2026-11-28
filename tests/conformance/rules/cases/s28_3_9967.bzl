//! case: s28_3_9967
//! doc: spec
//! section: 28.3
//! title: terminals chained on a receiver-borrowed IOrderedEnumerable call all read the live stored query
//! rule: Borrow, source = the receiver.
//! cites: 28.3
//! expect: run
//! output: 0
//! notes: Harvested from the #9801 review (r43-rev-c250-9801, probe p10_terminals).
//!   IOrderedEnumerable<int> is outside the iterable head set (row 2), so an unmarked instance method
//!   returning it falls under row 4: the call result is a borrow whose source is the receiver, never
//!   an owned temporary, so the call-statement end must not dispose it and the stored ordered query
//!   stays valid. Trace: Last()=18, Any()=true, Sum()=76, Max()=25, ElementAt(1)=21,
//!   Contains(18)=true, Where(x>12).Count()=3, First() through a bound local = 25; keys x/10 are
//!   1,2,2,1 so the descending stable order is 25,21,12,18. Each of the 200 iterations checks every
//!   value, so the single printed line is 0 when every read is correct. On the base compiler the
//!   temporary was freed and the read was a use after free.
module Conf;
public class H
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
      if h.Ord().Last() <> 18 then bad += 1; end if;
      if not h.Ord().Any() then bad += 1; end if;
      if h.Ord().Sum() <> 76 then bad += 1; end if;
      if h.Ord().Max() <> 25 then bad += 1; end if;
      if h.Ord().ElementAt(1) <> 21 then bad += 1; end if;
      if h.Ord().Contains(18) = false then bad += 1; end if;
      if h.Ord().Where(lambda(x) => x > 12).Count() <> 3 then bad += 1; end if;
      var q := h.Ord();
      if q.First() <> 25 then bad += 1; end if;
    end for;
    Console.WriteLine(bad);
    return 0;
  end Main;
end Program;
