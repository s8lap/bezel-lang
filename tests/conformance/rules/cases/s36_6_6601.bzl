//! case: s36_6_6601
//! doc: spec
//! section: 36.6
//! title: a formation over a generic method at a Task-family argument is refused
//! rule: a member whose declared type or signature contains, anywhere
//!   within a parameter's declared type, a function type whose
//!   return slot is a bare type parameter is inadmissible at an
//!   instantiation substituting a `Task`-family type
//!   (`Task`/`Task<T>`/`OwningTask<T>`) for that parameter
//! cites: 36.6, 3.6, 27.6
//! expect: reject
//! diagnostic: bare type parameter
module Conf;
// trace: Make<T>(f: () -> T) declares a parameter whose type is a function type whose return slot is the bare type parameter T; substituting a Task-family type for T is inadmissible, so the formation is a compile error.
import System.Threading.Tasks;

public class Q
  public static method Make<T>(f: () -> T): T => f();
end Q;

public class Program
  public static method Main()
    var g: (() -> Task<int>) -> Task<int> := Q.Make<Task<int>>;
  end Main;
end Program;
