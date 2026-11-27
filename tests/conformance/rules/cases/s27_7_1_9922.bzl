//! case: s27_7_1_9922
//! doc: spec
//! section: 27.7.1
//! title: an instance generic identity call bound to a local yields a function value equal to its argument
//! rule: A reference that captures no receiver — a static method reference to `M`, or the extension-method reference to `M` that [§27.6](#sec-method-references) forms type-qualified, the receiver being the function's first parameter — equals every other such reference to `M`
//! cites: 27.7.1, 27.7, 28.9
//! expect: run
//! stdout: 1000
//! notes: Harvested from the #9578 review (r43-rev-m237-9578, p2_inst_bind; an equality read is added so the
//!   rule decides the output). `b.Gen(r)` is an instance generic method returning its argument, so the
//!   local `q` holds the same reference to the static method P as `r`, and `q = r` is true: +1. q(1) and
//!   r(1) are each 2: +4. 5 per iteration, 200 iterations = 1000.
module Conf;

public class B
  public method Gen<T>(f: T): T => f;
end B;

public class Program
  static method P(x: int): int => x + 1;

  public static method Main()
    var b := new B();
    var t := 0;
    for var i in 0 ..< 200 do
      var r: (int) -> int := P;
      var q := b.Gen(r);
      if q = r then t := t + 1; end if;
      t := t + q(1) + r(1);
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
