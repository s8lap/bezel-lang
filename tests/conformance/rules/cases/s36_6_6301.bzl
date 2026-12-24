//! case: s36_6_6301
//! doc: spec
//! section: 36.6
//! title: a Task-family substitution at a bare-parameter function slot is refused
//! rule: a member whose declared type or signature contains, anywhere within a parameter's declared type, a function type whose return slot is a bare type parameter is inadmissible at an instantiation substituting a `Task`-family type (`Task`/`Task<T>`/`OwningTask<T>`) for that parameter
//! cites: 36.6, 3.6, 14.2
//! expect: reject
//! diagnostic: `Task`-family type
//! notes: Derived from the #11099 fix's refused shape: `Make<T>(f: () -> T): T`
//!   declares a parameter whose type carries a function type whose return
//!   slot is the bare type parameter `T`, and binding `T` to the
//!   `Task`-family type `Task<int>` is inadmissible at that instantiation.

module Conf;
import System;
import System.Threading.Tasks;
public class Q
  public static method Make<T>(f: () -> T): T => f();
end Q;
public class Program
  public static method Main(): int
    using var t := Q.Make<Task<int>>(lambda() => Task.FromResult(3));
    Console.WriteLine(t.Result);
    return 0;
  end Main;
end Program;
