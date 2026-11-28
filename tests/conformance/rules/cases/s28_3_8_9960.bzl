//! case: s28_3_8_9960
//! doc: spec
//! section: 28.3.8
//! title: a stored closure over an int field bound from a record pattern is admitted
//! rule: a captured value that carries no borrow — a value type that holds none, a null-source value, a
//!   `string` — contributes nothing
//! cites: 28.3.8, 19.3, 35.5
//! expect: run
//! stdout: 39800
//! issue: 9710
//! notes: Harvested from the #9710 review (r43-rev-c181-9710, p11_record_int). A record pattern binds the
//!   int a; no borrow, so the closure may be stored. Sum of 2i for i in 0..199 is 39800.
module Conf;

public class Box
  public v: int;
  public constructor(x: int)
    v := x;
  end constructor;
end Box;

public record P(a: int, b: Box);

public class Program
  public static method Reg(p: P, xs: Array<() -> int>)
    case p of
      P(a, _) => xs.Add(lambda() => a)
    end case;
  end Reg;
  public static method Main()
    var fs := new Array<() -> int>();
    var i := 0;
    while i < 200 do
      using var bx := new Box(i);
      Program.Reg(new P(i * 2, bx), fs);
      i := i + 1;
    end;
    var total := 0;
    for var f in fs do total := total + f(); end;
    Console.WriteLine(total);
  end Main;
end Program;
