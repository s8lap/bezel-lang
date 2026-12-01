//! case: s26_5_0080
//! doc: spec
//! section: 26.5
//! title: const, static field and property, static method and enum constant through a type name are admitted
//! rule: the chain resolves against the type's nested types, enum constants and static members, declared or inherited
//! cites: 26.5, 2.7, 22.12
//! expect: run
//! output: 36
//!   True
//! notes: Admitting twin of s26_5_0075, from the #9915 review (probe a05_members_via_type). Trace. K = 3,
//!   S = 7, P = 11, M() = 13, and `new Outer.Inner(2).A` = 2 (a nested type through the type name), so
//!   3 + 7 + 11 + 13 + 2 = 36. `Outer.Kind.Y = k` compares the enum constant reached through a nested type
//!   name with the local that holds it: True.
module Conf;

public class Outer
  public const K: int := 3;
  public static S: int := 7;
  public static property P: int => 11;
  public static method M(): int => 13;
  public record Inner(A: int);
  public enum Kind
    X, Y;
  end Kind;
end Outer;

public class Program
  public static method Main()
    var i := new Outer.Inner(2);
    var k := Outer.Kind.Y;
    Console.WriteLine(Outer.K + Outer.S + Outer.P + Outer.M() + i.A);
    Console.WriteLine(Outer.Kind.Y = k);
  end Main;
end Program;
