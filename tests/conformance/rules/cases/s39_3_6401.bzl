//! case: s39_3_6401
//! doc: spec
//! section: 39.3
//! title: a closure stored in a choice payload after the disposal is not used there
//! rule: Passing a closure after the kill is a use of the variable where the parameter is call-
//!   bounded
//! cites: 39.3, 35.4
//! expect: run
//! output: stored
module Conf;

public class R
  public N: int;
  public constructor(n: int) N := n; end constructor;
  public method Get(): int => N;
end R;
public choice Job Run(work: () -> int), Idle; end Job;

public class Program
  public static method Main()
    var value := new R(7);
    var read := lambda() => value.Get();
    value.Dispose();
    var job := Job.Run(read);
    Console.WriteLine((case job of Run(_) => "stored", Idle => "idle"));
  end Main;
end Program;
