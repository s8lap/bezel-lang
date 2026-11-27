//! case: s27_7_1_9920
//! doc: spec
//! section: 27.7.1
//! title: a generic identity call over a function-typed local works as a callee and equals its argument
//! rule: A reference that captures no receiver — a static method reference to `M`, or the extension-method reference to `M` that [§27.6](#sec-method-references) forms type-qualified, the receiver being the function's first parameter — equals every other such reference to `M`
//! cites: 27.7, 27.7.1, 28.9
//! expect: run
//! stdout: 1200
//! notes: Harvested from the #9578 review (r43-rev-m237-9578, p5_callee_pos). `Gen<T>(f: T): T => f` returns
//!   its argument, so `Gen(r)` is the same function value as `r`: a reference to the static method P, which
//!   captures no receiver, so `Gen(Gen(r)) = r` is true. Trace per iteration: Gen(r)(1) = P(1) = 2;
//!   Gen(Gen(r))(2) = P(2) = 3; the comparison adds 1; 2 + 3 + 1 = 6; 200 iterations = 1200.
module Conf;

public class Program
  static method P(x: int): int => x + 1;
  static method Gen<T>(f: T): T => f;

  public static method Main()
    var t := 0;
    for var i in 0 ..< 200 do
      var r: (int) -> int := P;
      t := t + Gen(r)(1);
      t := t + Gen(Gen(r))(2);
      if Gen(Gen(r)) = r then t := t + 1; end if;
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
