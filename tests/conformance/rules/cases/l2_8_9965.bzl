//! case: l2_8_9965
//! doc: stdlib
//! section: 2.8
//! title: Min(selector) over an empty source raises InvalidOperationException with a record U (100 times)
//! rule: `Min`/`Max` — selector and no-selector forms alike — and `Average` raise
//!   `InvalidOperationException`
//! cites: 5, 2.8
//! expect: run
//! output: 100
//! issue: 9375
module Conf;

public record Pt(tag: int, cents: int): IComparable<Pt>
  public method CompareTo(other: Pt): int
    if cents < other.cents then return -1; end if;
    if cents > other.cents then return 1; end if;
    return 0;
  end CompareTo;
end Pt;

public class Counter
  public n: int;

  public constructor()
    this.n := 0;
  end constructor;

  public method Bump()
    n := n + 1;
  end Bump;
end Counter;

public class Program
  public static method Main()
    var c := new Counter();
    var k := 2;
    for var i in 0 ..< 100 do
      var a := new Array<Pt>();
      try
        var lo := a.Min(lambda(p) => new Pt(p.tag + k, p.cents));
        c.n := c.n + 1000;
      catch
        InvalidOperationException => c.Bump()
      end;
    end for;
    Console.WriteLine(c.n);
  end Main;
end Program;
