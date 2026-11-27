//! case: s27_7_1_9911
//! doc: spec
//! section: 27.7.1
//! title: a getter returning a stored closure yields a value equal to it on either side of =, 200x
//! rule: A **lambda** (closure) value equals only itself — reference equality on the closure instance.
//! cites: 27.7.1, 28.9
//! expect: run
//! output: 600
//!   4200
//! notes: Harvested from the #9513 review (r43-rev-m212-9513, probe p1). Get() and GetBlock() both
//!   return the one closure stored in _cb, so each comparison of a returned value with g, with the
//!   other getter's result or with the field is reference equality on the same closure instance: three
//!   true comparisons per iteration give 600, and the <> over two returns is false. Every closure stays
//!   callable after the comparisons, and each iteration adds 7 + 7 + 7: 4200.
module Conf;

public class Holder
  public _cb: (int) -> int;

  public constructor()
    this._cb := lambda(x: int) => x * 7;
  end constructor;

  public method Get(): (int) -> int => this._cb;

  public method GetBlock(): (int) -> int
    return this._cb;
  end GetBlock;
end Holder;

public class Program
  public static method Main()
    var h := new Holder();
    var g := h.Get();
    var t := 0;
    var sum := 0;
    for var i in 0 ..< 200 do
      if h.Get() = g then t := t + 1; end if;
      if g = h.GetBlock() then t := t + 1; end if;
      if h.Get() <> h.GetBlock() then t := t + 1000; end if;
      if h.Get() = h._cb then t := t + 1; end if;
      sum := sum + h._cb(1) + g(1) + h.Get()(1);
    end for;
    Console.WriteLine(t);
    Console.WriteLine(sum);
  end Main;
end Program;
