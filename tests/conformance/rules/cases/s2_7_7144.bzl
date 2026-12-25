//! case: s2_7_7144
//! doc: spec
//! section: 2.7
//! title: a class's type parameter named Task is the type in a member's signature
//! rule: The type parameters in scope are among the types this rule finds, each of arity 0,
//!   and like every type found here they are matched by name and arity
//! cites: 2.7, 2.3, 14.1
//! expect: run
//! stdout: 70000000000
//! issue: 11444
//! notes: Harvested from the #11444 review's corpus-candidates
//!   (l2_7_11444_0001 and the a0xx family). The class's own type parameter
//!   is named `Task`; §2.7's rule 1 finds the type parameter at the type's
//!   own link, so the constructor's parameter type `Task` is the type
//!   parameter and not the built-in task type. The class is instantiated at
//!   `long`, so the argument is a long and the field holds it at its width. The
//!   corpus's own search for this sentence ("The type parameters in scope are
//!   among the types this rule finds") found no row before this band.
module Conf;
import System;
import System.Threading;

public class Box<Task>
  public v: Task;
  public constructor(x: Task)
    v := x;
  end constructor;
end Box;

public class Program
  public static method Main(): int
    using var b := new Box<long>(70000000000L);
    Console.WriteLine(b.v);
    return 0;
  end Main;
end Program;
