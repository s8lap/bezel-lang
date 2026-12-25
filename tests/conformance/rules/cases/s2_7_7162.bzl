//! case: s2_7_7162
//! doc: spec
//! section: 2.7
//! title: a scope whose type parameter is named Task does not reach the built-in task type
//! rule: The type parameters in scope are among the types this rule finds, each of arity 0,
//!   and like every type found here they are matched by name and arity
//!   ... A type parameter is found at the link of the declaration that declares it: a
//!   method's or a generic extension block's (§26.4) in local scope, a type's at that type's
//!   own position in the *Through nesting* chain below
//! cites: 2.7, 2.3, 14.1
//! expect: reject
//! diagnostic: type parameter `Task` has no static member `FromResult`
//! issue: 11444
//! notes: Harvested from the #11444 review's corpus-candidates (the a0xx
//!   family's refused arm). The type parameter is found at the link of the
//!   declaration that declares it, so inside the class the bare name `Task`
//!   is the type parameter and not the always-available task type; the
//!   built-in's static member is therefore not reachable under that name,
//!   and the call is refused where it is written. The reading of the same
//!   rule that admits the call is s2_3_7145, the built-in reached by its
//!   qualified name at a method's link — and that row is RED on this tree,
//!   because the compiler resolves the qualified name to the type parameter
//!   too; that is issue #11444. s2_7_7144 is the same rule's other
//!   accepting reading, the type parameter in a member signature at the
//!   class's own link. The corpus's own search for this sentence ("The
//!   type parameters in scope are among the types this rule finds") found
//!   no row before this band.
module Conf;
import System;
import System.Threading;

public class Box<Task>
  public method M(): int
    using var t := Task.FromResult<int>(1);
    return 0;
  end M;
end Box;

public class Program
  public static method Main(): int
    Console.WriteLine(1);
    return 0;
  end Main;
end Program;
