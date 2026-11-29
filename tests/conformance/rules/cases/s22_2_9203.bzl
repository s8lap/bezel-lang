//! case: s22_2_9203
//! doc: spec
//! section: 22.2
//! title: a generic arrow method that forwards to another generic arrow method returns the field string
//! rule: When the body is a single expression, `=> expression` replaces the block.
//! cites: 22.2, 28.9, 28.3.11
//! expect: run
//! stdout: 970
//! notes: Harvested from the #9874 review (r43-rev-c296-9874, probe a_nested_gen; 100 iterations instead of
//!   200). Let L = 290, the sum over i in 0..99 of the length of the string built from i (one letter plus
//!   the digits of i: 10*2 + 90*3). Outer returns n, Outer2 appends "!" so n+1, b.Name.Length is n: 3n+1
//!   per iteration, so 3L + 100 = 970. A leak or double release is invisible to a corpus run: this row
//!   pins the accepted program and its printed value.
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
  public static method Outer<T>(b: Box, t: T): string => Get<T>(b, t);
  public static method Outer2<T>(b: Box, t: T): string => Get<T>(b, t) + "!";
  public static method Main()
    var acc := 0;
    for var i in 0..<100 do
      var b := new Box("b" + i.ToString());
      acc := acc + Outer<int>(b, 1).Length + Outer2<int>(b, 1).Length + b.Name.Length;
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
