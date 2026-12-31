//! case: s39_2_7980
//! doc: spec
//! section: 39.2
//! title: a function value read from a field is no borrow of the object it was read from
//! rule: `x.Run(move x)` over a field or property `Run` of a function type has no receiver
//! cites: 39.2, 39.1
//! expect: run
//! output: disposed 1
//!   1
//! issue: 11641
module Conf;

public class Job
  public V: int;
  public Run: (owned Job) -> int;

  public constructor(v: int)
    V := v;
    Run := lambda(owned j: Job): int => j.V;
  end constructor;

  destructor
    Console.WriteLine($"disposed {V}");
  end destructor;
end Job;

public class Program
  public static method Main()
    var x := new Job(1);
    Console.WriteLine(x.Run(move x));
  end Main;
end Program;
