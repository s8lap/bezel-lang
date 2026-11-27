//! case: s9_4_9754
//! doc: spec
//! section: 9.4
//! title: a unit-result lambda formed in a record method writes the by-copy component into a holder
//! rule: captures the fixed receiver value by copy, taken at the closure's formation into its heap
//!   capture cell
//! cites: 9.4, 27.5
//! expect: run
//! stdout: 1200
module Conf;

public class Holder
  public s: string := "";
end Holder;

public record N(Name: string, Age: int)
  public method Outer(): (Holder) -> () => lambda(h: Holder) => do
    h.s := Name + "u";
  end;
end N;

public class Program
  public static method Main()
    var total := 0;
    for var i in 0 ..< 200 do
      using var h := new Holder();
      do
        var n := new N("p" + (i + 1000).ToString(), 30);
        var g := n.Outer();
        g(h);
      end;
      total := total + h.s.Length;
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
