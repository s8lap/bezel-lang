//! case: s14_1_7163
//! doc: spec
//! section: 14.1
//! title: a generic type named with more type arguments than it declares is refused
//! rule: Every such reference supplies exactly the declared number of type arguments.
//!   Bezel has no raw and no open generic type reference: `Box` bare and
//!   `Box<int, string>` are equally compile errors at a `class Box<T>`, each naming
//!   the declared arity
//! cites: 14.1, 2.2
//! expect: reject
//! diagnostic: generic-argument count does not match type's generic-parameter count
//! issue: 3524
//! notes: Written from §14.1's arity sentence, at the arity shape the
//!   #3524 fix's own reading rests on (an instantiation is a type of its
//!   own, so it has its own compiled constructors); the #3524 review's
//!   corpus-candidates carry no arity probe, so this row has no probe of
//!   its own. The rule says every such reference supplies exactly the
//!   declared number of type arguments, and that Bezel has no raw and no
//!   open generic type reference: `Box<int, string>` at a `class Box<T>` is
//!   a compile error naming the declared arity. The corpus's own search for
//!   this sentence ("Every such reference supplies exactly the declared
//!   number of type arguments") found no row that used it, and its search
//!   for the arity rows of this section found no row for a generic type
//!   named with too many type arguments. The other arm of the same sentence
//!   is s14_1_7168, the bare `Box`; the accepting arm at the same
//!   declaration is s14_1_7176.
module Conf;
import System;

public class Box<T>
  public v: T;
  public constructor(x: T)
    v := x;
  end constructor;
end Box;

public class Program
  public static method M(b: Box<int, string>): int => 0;
  public static method Main(): int
    Console.WriteLine(1);
    return 0;
  end Main;
end Program;
