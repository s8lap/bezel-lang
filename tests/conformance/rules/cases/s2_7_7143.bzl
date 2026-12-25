//! case: s2_7_7143
//! doc: spec
//! section: 2.7
//! title: a method's type parameter named Task is the type in a type position
//! rule: The type parameters in scope are among the types this rule finds, each of arity 0,
//!   and like every type found here they are matched by name and arity
//! cites: 2.7, 2.3, 14.1
//! expect: run
//! stdout: 70000000000
//! issue: 11444
//! notes: Harvested from the #11444 review's corpus-candidates
//!   (a001_lambda_in_generic_method_task and the a0xx family). The method's
//!   own type parameter is named `Task`, and the task type is an
//!   always-available name that §2.3 says may be shadowed; §2.7's rule 1
//!   finds the type parameter first, so `x: Task` and the return type `Task`
//!   are the type parameter and not the built-in task type. The call
//!   instantiates the method at `long`, so the argument is a long and comes
//!   back at its width — the built-in task type would admit no such
//!   argument. The corpus's own search for this sentence ("The type
//!   parameters in scope are among the types this rule finds") found no row
//!   before this band. MEASURED on this tree: the program is refused with
//!   "a borrow may not be returned through the non-`async` `Task`-family return
//!   `Task<…>`" — the return type resolved to the built-in task family, not
//!   to the type parameter — which is the divergence issue #11444 describes.
module Conf;
import System;
import System.Threading;

public class Program
  public static method Main(): int
    Console.WriteLine(F<long>(70000000000L));
    return 0;
  end Main;
  public static method F<Task>(x: Task): Task => x;
end Program;
