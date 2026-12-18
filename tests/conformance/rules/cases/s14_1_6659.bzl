//! case: s14_1_6659
//! doc: spec
//! section: 14.1
//! title: a direct call of a generic class's virtual method at T = string returns the string argument
//! rule: An instantiation of a generic declaration is the constructed type or constructed member obtained
//!   by substituting type arguments for its type parameters
//! cites: 14.1, 12.1
//! expect: run
//! stdout: 1390
//! notes: Harvested from rev-m45 (narrow #10763): the reference-typed instantiation.
module Conf;

public class Picker<T>
  public virtual method Pick(a: T, b: T, c: bool): T
    if c then return a; end;
    return b;
  end Pick;
end Picker;

public class Program
  public static method Main(): int
    var acc: int := 0;
    using var p := new Picker<string>();
    for var i in 0..<200 do
      var a := i.ToString() + "abcdefgh"; var b := "q" + i.ToString();
      var r := p.Pick(a, b, i mod 2 = 0);
      acc := acc + r.Length;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
