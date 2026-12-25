//! case: s2_3_6601
//! doc: spec
//! section: 2.3
//! title: a user type may take an always-available name
//! rule: every other always-available name may be shadowed by local
//!   declarations under the normal name-resolution rules
//! cites: 2.3, 2.7
//! expect: run
//! stdout: 7
module Conf;
// trace: Task is not among the names that cannot be shadowed, so the user's declaration may take the name; the call resolves to the user's Delay, which returns 7.

public class Task
  public static method Delay(ms: long): int
    return 7;
  end Delay;
end Task;

public class Program
  public static method Main()
    var v: long := 200L;
    Console.WriteLine(Task.Delay(v));
  end Main;
end Program;
