//! case: s14_1_7176
//! doc: spec
//! section: 14.1
//! title: a generic type named with exactly its declared type arguments is admitted
//! rule: Every such reference supplies exactly the declared number of type arguments.
//! cites: 14.1, 2.2
//! expect: run
//! stdout: 1
//! issue: 3524
//! notes: The accepting twin of s14_1_7168: the SAME class named with its one
//!   type argument, `Box<int>`, supplies exactly the declared number of type
//!   arguments and is admitted where the bare `Box` of s14_1_7168 and the
//!   `Box<int, string>` of s14_1_7163 are compile errors naming the declared
//!   arity. Written from §14.1's arity sentence, at the arity shape the
//!   #3524 fix's own reading rests on; the #3524 review's corpus-candidates
//!   carry no arity probe, so this row has no probe of its own. The corpus's
//!   own search for this sentence ("Every such reference supplies exactly the
//!   declared number of type arguments") found no row that used it.
module Conf;
import System;

public class Box<T>
  public v: T;
  public constructor(x: T)
    v := x;
  end constructor;
end Box;

public class Program
  public static method M(b: Box<int>): int => 0;
  public static method Main(): int
    Console.WriteLine(1);
    return 0;
  end Main;
end Program;
