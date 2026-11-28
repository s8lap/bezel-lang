//! case: s28_3_7_9612
//! doc: spec
//! section: 28.3.7
//! title: move of an owned user-method result named like a stdlib borrow producer is admitted
//! rule: adopts owned state from the marked transfer, exactly as it would from a fresh producer
//! cites: 28.3.7, 28.3.4, 28.3.5
//! expect: run
//! stdout: 1200
//! issue: 9711
//! notes: Harvested from the #9711 review (new/n01): methods named Get, First and Min that the stdlib declares as borrow
//!   producers, here declared `owned`: the declared `owned` return decides (28.3.4 any-call row, 1: `owned T` is Owned),
//!   not the name. Guards a name-keyed over-rejection of `move`. Each pass moves three fresh owners: 1 + 2 + 3 = 6, 200x.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Box
  public method Get(): owned Pt return new Pt(1); end Get;
  public method First(): owned Pt return new Pt(2); end First;
  public method Min(): owned Pt return new Pt(3); end Min;
end Box;

public class Program
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      using var h := new Box();
      var b := h.Get();
      using var y := move b;
      var c := h.First();
      using var z := move c;
      var d := h.Min();
      using var w := move d;
      sum += y.v + z.v + w.v;
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
