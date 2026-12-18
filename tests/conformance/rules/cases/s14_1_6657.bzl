//! case: s14_1_6657
//! doc: spec
//! section: 14.1
//! title: a direct call of a generic class's virtual method at T = long returns the full 64-bit argument
//! rule: An instantiation of a generic declaration is the constructed type or constructed member obtained
//!   by substituting type arguments for its type parameters
//! cites: 14.1, 12.1
//! expect: run
//! stdout: 1288490208700
//! notes: Harvested from rev-m45 (narrow #10763): the instantiation Picker<long> has the constructed
//!   member Pick(long, long, bool): long.
module Conf;

public class Picker<T>
  public virtual method Pick(a: T, b: T, c: bool): T
    if c then return a; end;
    return b;
  end Pick;
end Picker;

public class Program
  public static method Main(): int
    var acc: long := 0;
    using var p := new Picker<long>();
    for var i in 0..<200 do
      var a: long := 4294967296 + i; var b: long := 8589934592 + i;
      var r := p.Pick(a, b, i mod 2 = 0);
      acc := acc + r;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
