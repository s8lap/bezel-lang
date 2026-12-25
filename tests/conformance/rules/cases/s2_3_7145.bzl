//! case: s2_3_7145
//! doc: spec
//! section: 2.3
//! title: the qualified System.Threading.Task reaches the built-in inside a scope that shadows Task
//! rule: The imported name is reached by qualification (its module name or an alias); the
//!   always-available one by its module's qualified name (`System.Exception`;
//!   `System.Threading.Task` under `import System.Threading;`; §2.7 rule 2)
//! cites: 2.3, 2.7, 14.1
//! expect: run
//! stdout: 42
//! issue: 11444, 11498
//! notes: Harvested from the #11444 review's corpus-candidates
//!   (a012_qualified_task_inside_shadow_scope). The method's type parameter
//!   is named `Task`, so the BARE name inside the method's scope is the type
//!   parameter; the qualified spelling reaches the always-available task type
//!   by its module's qualified name, so the call is the built-in's and the
//!   result is the value it was given. The other reading of §2.7's rule 1 is
//!   s2_7_7143, the bare `Task` in a type position at a method's link; that
//!   row is RED on this tree too, but for the OPPOSITE reason — there the
//!   compiler resolves the name to the built-in task type, here it resolves
//!   the QUALIFIED name to the type parameter. MEASURED on this tree: the
//!   qualified spelling is refused with "no member `Result` on bare type
//!   parameter `Task`" — the name resolved to the type parameter, not to the
//!   always-available task type. The qualified spelling's shape is issue
//!   #11498's (an always-available name is not reachable by its module's
//!   qualified name); #11444 is the bare-name reading, and its fix does not
//!   reach the qualified spelling.
module Conf;
import System;
import System.Threading;

public class Program
  public static method Main(): int
    Console.WriteLine(F<int>(7));
    return 0;
  end Main;
  public static method F<Task>(x: Task): int
    using var t := System.Threading.Task.FromResult<int>(42);
    return t.Result;
  end F;
end Program;
