//! case: l2_8_9964
//! doc: stdlib
//! section: 2.8
//! title: Max(selector) over an empty source raises InvalidOperationException (capturing selector, 100
//!   times)
//! rule: `Min`/`Max` — selector and no-selector forms alike — and `Average` raise
//!   `InvalidOperationException`
//! cites: 5
//! expect: run
//! output: 100
//! issue: 9375
//! notes: Every iteration raises on the empty source, so each adds 1. The corpus has no leak oracle; this
//!   pins that the raise is delivered every time.
module Conf;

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
      var a := new Array<int>();
      try
        var hi := a.Max(lambda(x) => x + k);
        c.n := c.n + 1000;
      catch
        InvalidOperationException => c.Bump()
      end;
    end for;
    Console.WriteLine(c.n);
  end Main;
end Program;
