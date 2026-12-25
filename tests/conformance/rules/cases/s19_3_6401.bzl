//! case: s19_3_6401
//! doc: spec
//! section: 19.3
//! title: a class pattern over a generic class matches only its own instantiation
//! rule: Type patterns without binding: `string`, `int`, `Dog`. Subtypes match:
//!   a `Dog` value matches an `Animal` pattern, and an interface pattern matches
//!   where `is` would succeed, variance included (§12.7).
//! cites: 19.3, 12.7
//! expect: run
//! output: a
//!   b
//! notes: Harvested from the rv-10987 review's harvest list, program F08,
//!   trimmed to the two patterns it is about. The value is a Box<int>, so the
//!   Box<int> pattern matches it and the Box<string> pattern does not: the
//!   pattern head names a type, and only subtypes of the named type match, so
//!   Box<string> - a different type from Box<int> - matches nothing.
module M;

public class Box<T>
  public V: int := 3;
end Box;

public class Program
  public static method Main()
    using var a := new Box<int>();
    Console.WriteLine((case a of Box<int> => "a", _ => "b"));
    Console.WriteLine((case a of Box<string> => "x", _ => "b"));
  end Main;
end Program;
