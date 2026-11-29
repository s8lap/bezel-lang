//! case: s22_2_9204
//! doc: spec
//! section: 22.2
//! title: a generic arrow method over a temporary Box and over a string argument return their strings
//! rule: When the body is a single expression, `=> expression` replaces the block.
//! cites: 22.2, 28.9, 28.3.11
//! expect: run
//! stdout: 580
//! notes: Harvested from the #9874 review (r43-rev-c296-9874, probe a_ctor_temp_param; 100 iterations instead
//!   of 200). Let L = 290, the sum over i in 0..99 of the length of the string built from i (one letter
//!   plus the digits of i: 10*2 + 90*3). Get over the temporary Box (name "t"+i) is n; GetS over "p"+i is
//!   n: 2n per iteration, 2L = 580. A leak or double release is invisible to a corpus run: this row pins
//!   the accepted program and its printed value.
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
  public static method GetS<T>(s: string, t: T): string => s;
  public static method Main()
    var acc := 0;
    for var i in 0..<100 do
      acc := acc + Get<int>(new Box("t" + i.ToString()), 1).Length + GetS<int>("p" + i.ToString(), 1).Length;
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
