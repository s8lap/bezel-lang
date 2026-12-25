//! case: s14_1_7177
//! doc: spec
//! section: 14.1
//! title: a generic type's own declaration names the current instantiation with its own parameter
//! rule: The rule holds inside a generic type's own declaration — its member
//!   bodies, field initializers and member signatures: there, too, the bare `Box`
//!   fixes arity 0 (§2.2), and the current instantiation is spelled with the type's
//!   own parameters, `Box<T>`
//! cites: 14.1, 2.2
//! expect: run
//! stdout: 1
//! issue: 3524
//! notes: The accepting twin of s14_1_7169: the SAME class whose member
//!   signature names the current instantiation with the type's own parameter,
//!   `Box<T>`, which supplies exactly the declared number of type arguments
//!   and is admitted where the bare `Box` of s14_1_7169 is a compile error
//!   naming the declared arity. Written from §14.1's arity sentence, at the
//!   arity shape the #3524 fix's own reading rests on; the #3524 review's
//!   corpus-candidates carry no arity probe, so this row has no probe of its
//!   own. The corpus's own search for this sentence ("The rule holds inside a
//!   generic type's own declaration") found no row that used it.
module Conf;
import System;

public class Box<T>
  public v: T;
  public constructor(x: T)
    v := x;
  end constructor;
  public method M(b: Box<T>): int => 0;
end Box;

public class Program
  public static method Main(): int
    Console.WriteLine(1);
    return 0;
  end Main;
end Program;
