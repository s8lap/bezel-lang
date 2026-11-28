//! case: s27_5_9689
//! doc: spec
//! section: 27.5
//! title: a block property getter whose lambda writes a captured string returns the written value
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa.
//! cites: 27.5, 28.9
//! expect: run
//! output: 164
//! issue: 9785
//! notes: Harvested from the #9785 review (r43-rev-c222-9785, probe e18_getter). Leak-only on the base (stdout
//!   identical). The getter's body forms f over its local t; N = j mod 8 and P = "pp" + j.
module Conf;

public class Box
  public N: int := 0;
  public P: string := "pp";

  public property V: string
    get => do
      var t := P + "x";
      var f := lambda() => do t := t + "r"; end;
      if N > 1 then
        f();
        if N = 3 then
          return t;
        end if;
      end if;
      return "e";
    end;
  end V;
end Box;

public class Program
  public static method Main(): int
    var total := 0;
    var b := new Box();
    for var j in 0 ..< 100 do
      b.N := j mod 8;
      b.P := "pp" + j.ToString();
      total := total + b.V.Length;
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
