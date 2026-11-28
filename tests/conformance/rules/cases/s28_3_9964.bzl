//! case: s28_3_9964
//! doc: spec
//! section: 28.3
//! title: a virtual call returning IOrderedEnumerable through a base reference is a receiver borrow
//! rule: Borrow, source = the receiver.
//! cites: 28.3
//! expect: run
//! output: 0
//! notes: Harvested from the #9801 review (r43-rev-c250-9801, probe p3_virtual). IOrderedEnumerable<int>
//!   is outside the iterable head set (row 2), so an unmarked instance method returning it falls
//!   under row 4: the call result is a borrow whose source is the receiver, never an owned temporary,
//!   so the call-statement end must not dispose it and the stored ordered query stays valid. Trace:
//!   b.Ord() dispatches to D.Ord (descending [30,10,20]) : First() = 30; d.Ord().Count() = 3; bad
//!   stays 0. Each of the 200 iterations checks every value, so the single printed line is 0 when
//!   every read is correct. On the base compiler the temporary was freed and the read was a use after
//!   free.
module Conf;
public class B
  protected owned _a: Array<int>;
  protected owned _ord: IOrderedEnumerable<int>;
  public constructor()
    _a := [3, 1, 2];
    _ord := _a.OrderBy(lambda(x) => x);
  end constructor;
  public virtual method Ord(): IOrderedEnumerable<int> => _ord;
end B;
public class D: B
  private owned _b: Array<int>;
  private owned _ord2: IOrderedEnumerable<int>;
  public constructor()
    base();
    _b := [30, 10, 20];
    _ord2 := _b.OrderByDescending(lambda(x) => x);
  end constructor;
  public override method Ord(): IOrderedEnumerable<int> => _ord2;
end D;
public static class Program
  public static method Main(): int
    var bad := 0;
    for var i in 0..<200 do
      using var d := new D();
      var b: B := d;
      if b.Ord().First() <> 30 then bad += 1; end if;
      if d.Ord().Count() <> 3 then bad += 1; end if;
    end for;
    Console.WriteLine(bad);
    return 0;
  end Main;
end Program;
