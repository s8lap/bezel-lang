//! case: s36_6_6603
//! doc: spec
//! section: 36.6
//! title: the same formation at a non-Task argument is admitted
//! rule: Every non-mint substitution is untouched; a bare parameter in
//!   a function type's parameter slots, or as a plain parameter
//!   type (`Pick<T>(a: T, b: T): T` at `T = Task<int>` — a sound
//!   argument-sourced lend), is outside this rule.
//! cites: 36.6, 27.6
//! expect: run
//! stdout: ok
module Conf;
// trace: The substitution is int, not a Task-family type, so the rule's own carve-out leaves it outside the rule; the formation is admitted and the program prints ok.

public class Q
  public static method Make<T>(f: () -> T): T => f();
end Q;

public class Program
  public static method Main()
    var g: (() -> int) -> int := Q.Make<int>;
    Console.WriteLine("ok");
  end Main;
end Program;
