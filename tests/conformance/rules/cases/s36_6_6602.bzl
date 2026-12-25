//! case: s36_6_6602
//! doc: spec
//! section: 36.6
//! title: a class instantiated at a Task-family argument is refused
//! rule: a member whose declared type or signature contains, anywhere
//!   within a parameter's declared type, a function type whose
//!   return slot is a bare type parameter is inadmissible at an
//!   instantiation substituting a `Task`-family type
//!   (`Task`/`Task<T>`/`OwningTask<T>`) for that parameter
//! cites: 36.6, 3.6, 2.2
//! expect: reject
//! diagnostic: bare type parameter
module Conf;
// trace: S<T>'s member Run(f: () -> T) has the same shape; the instantiation S<Task<int>> substitutes a Task-family type for that bare type parameter, so the instantiation is refused.
import System.Threading.Tasks;

public class S<T>
  public method Run(f: () -> T): T => f();
end S;

public class Program
  public static method Main()
    using var s := new S<Task<int>>();
  end Main;
end Program;
