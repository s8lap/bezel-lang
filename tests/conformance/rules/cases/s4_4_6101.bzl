//! case: s4_4_6101
//! doc: spec
//! section: 4.4
//! title: decimal equality reads the value, not the scale
//! rule: neither the scale *s* nor the sign of a zero is part of the value
//! cites: 4.4, 2.9
//! expect: run
//! output: True
//!   False
//!   True
//!   False
//! notes: Control for #10683 (decimal equality unaffected by the CompareTo fix).
module Conf;
public class Program
  public static method Main()
    var a: decimal := 1.5m;
    var b: decimal := 1.50m;
    var c: decimal := 2.5m;
    Console.WriteLine(a = b);
    Console.WriteLine(a = c);
    var ea: IEquatable<decimal> := a;
    Console.WriteLine(ea.Equals(b));
    Console.WriteLine(ea.Equals(c));
  end Main;
end Program;
