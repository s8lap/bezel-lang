//! case: s14_1_6658
//! doc: spec
//! section: 14.1
//! title: a direct call of a generic class's virtual method at T = double returns the double argument
//! rule: An instantiation of a generic declaration is the constructed type or constructed member obtained
//!   by substituting type arguments for its type parameters
//! cites: 14.1, 12.1
//! expect: run
//! stdout: 14875
//! notes: Harvested from rev-m45 (narrow #10763): the double instantiation.
module Conf;

public class Picker<T>
  public virtual method Pick(a: T, b: T, c: bool): T
    if c then return a; end;
    return b;
  end Pick;
end Picker;

public class Program
  public static method Main(): int
    var acc: double := 0;
    using var p := new Picker<double>();
    for var i in 0..<200 do
      var a: double := i * 1.5; var b: double := 0.25;
      var r := p.Pick(a, b, i mod 2 = 0);
      acc := acc + r;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
