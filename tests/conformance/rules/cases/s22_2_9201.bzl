//! case: s22_2_9201
//! doc: spec
//! section: 22.2
//! title: a generic arrow method returning a field string is consumed by nine plain consumers
//! rule: When the body is a single expression, `=> expression` replaces the block.
//! cites: 22.2, 28.9, 28.3.11
//! expect: run
//! stdout: 2810
//! notes: Harvested from the #9874 review (r43-rev-c296-9874, probe a_consumers_gen; 100 iterations instead of
//!   200). Let L = 290, the sum over i in 0..99 of the length of the string built from i (one letter plus
//!   the digits of i: 10*2 + 90*3). Per iteration: s.Length, Take, Ret, RetA, k.S, lst[0] and
//!   b.Name.Length are n each (n = name length), (Get + "x") and the interpolation with a y suffix are
//!   n+1 each: 9n+2, so the total is 9L + 200 = 2810. A leak or double release is invisible to a corpus
//!   run: this row pins the accepted program and its printed value.
module Conf;

public class Box
  public Name: string;
  public NameQ: string?;
  public constructor(n: string)
    Name := n;
    NameQ := n + "q";
  end constructor;
end Box;
public class Sink
  public S: string := "";
end Sink;

public class Program
  public static method Get<T>(b: Box, t: T): string => b.Name;
  public static method Take(s: string): int => s.Length;
  public static method Ret(b: Box): string
    return Get<int>(b, 1);
  end Ret;
  public static method RetA(b: Box): string => Get<int>(b, 1);
  public static method Main()
    var acc := 0;
    for var i in 0..<100 do
      var b := new Box("b" + i.ToString());
      var s := Get<int>(b, 1);
      acc := acc + s.Length + Take(Get<int>(b, 1)) + (Get<int>(b, 1) + "x").Length;
      acc := acc + $"{Get<int>(b, 1)}y".Length + Ret(b).Length + RetA(b).Length;
      var k := new Sink();
      k.S := Get<int>(b, 1);
      acc := acc + k.S.Length;
      var lst: Array<string> := [];
      lst.Add(Get<int>(b, 1));
      acc := acc + lst[0].Length + b.Name.Length;
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
