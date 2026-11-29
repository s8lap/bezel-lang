//! case: s22_2_9207
//! doc: spec
//! section: 22.2
//! title: an arrow method of a generic class returns its string field at every call spelling
//! rule: When the body is a single expression, `=> expression` replaces the block.
//! cites: 22.2, 28.9, 28.3.11
//! expect: run
//! stdout: 1160
//! notes: Harvested from the #9874 review (r43-rev-c296-9874, probe r_genclass_direct; 100 iterations instead
//!   of 200). Let L = 290, the sum over i in 0..99 of the length of the string built from i (one letter
//!   plus the digits of i: 10*2 + 90*3). NH<int> holds the name. Name().Length, (NameQ() ?? "").Length,
//!   NameQ()!.Length and f().Length (f := g.Name) are each n: 4n per iteration, 4L = 1160. A leak or
//!   double release is invisible to a corpus run: this row pins the accepted program and its printed
//!   value.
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
public class NH<T>
  private _s: string;
  public constructor(s: string)
    _s := s;
  end constructor;
  public method Name(): string => _s;
  public method NameQ(): string? => _s;
end NH;

public class Program
  public static method Main()
    var acc := 0;
    for var i in 0..<100 do
      var b := new Box("b" + i.ToString());
      var g := new NH<int>(b.Name);
      acc := acc + g.Name().Length + (g.NameQ() ?? "").Length + g.NameQ()!.Length;
      var f := g.Name;
      acc := acc + f().Length;
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
