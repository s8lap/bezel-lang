//! case: s35_3_6602
//! doc: spec
//! section: 35.3
//! title: a local that holds a capturing closure may not be stored in a choice payload
//! rule: an argument for a payload declared at a function type is a store that admits only a
//!   capture-free function value
//! cites: 35.3, 39.1
//! expect: reject
//! diagnostic: payload
module Conf;

public class R
  public N: int;
  public constructor(n: int) N := n; end constructor;
  public method Get(): int => N;
end R;
public choice Job Run(work: () -> int), Idle; end Job;

public class Program
  public static method Main()
    using var value := new R(7);
    var read := lambda() => value.Get();
    var job := Job.Run(read);
    Console.WriteLine((case job of Run(_) => "stored", Idle => "idle"));
  end Main;
end Program;
