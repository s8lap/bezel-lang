//! case: s22_2_9208
//! doc: spec
//! section: 22.2
//! title: an arrow method of an extension block returns a string argument, a concatenation and a field
//! rule: When the body is a single expression, `=> expression` replaces the block.
//! cites: 22.2, 28.9, 28.3.11
//! expect: run
//! stdout: 2040
//! notes: Harvested from the #9874 review (r43-rev-c296-9874, probe a_ext_direct; 100 iterations instead of
//!   200). Let L = 290, the sum over i in 0..99 of the length of the string built from i (one letter plus
//!   the digits of i: 10*2 + 90*3). With a: Array<int>: Echo(b.Name) is n, Echo("e"+b.Name) is n+1,
//!   Cat(b.Name) is n+1, Nm(b) is n, (NmQ(b) ?? "") is n+1 and b.Name.Length is n: 6n+3 per iteration, 6L
//!   + 300 = 2040. A leak or double release is invisible to a corpus run: this row pins the accepted
//!   program and its printed value.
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
extension Array<T>
  public method Echo(s: string): string => s;
  public method Cat(s: string): string => s + "!";
  public method Nm(b: Box): string => b.Name;
  public method NmQ(b: Box): string? => b.NameQ;
end;

public class Program
  public static method Main()
    var acc := 0;
    var a: Array<int> := [1, 2];
    for var i in 0..<100 do
      var b := new Box("b" + i.ToString());
      acc := acc + a.Echo(b.Name).Length + a.Echo("e" + b.Name).Length + a.Cat(b.Name).Length;
      acc := acc + a.Nm(b).Length + (a.NmQ(b) ?? "").Length + b.Name.Length;
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
