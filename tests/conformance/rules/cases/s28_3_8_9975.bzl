//! case: s28_3_8_9975
//! doc: spec
//! section: 28.3.8
//! title: a choice payload holding a scope-bound local cannot be assigned to an outer local
//! rule: A borrow may not be assigned to a local whose scope strictly encloses the borrow's
//!   source's scope
//! cites: 28.3, 35.4
//! expect: reject
//! diagnostic: outlive
//! issue: 10909
//! notes: Harvested from the #10909 issue repro (rv-10003).
module Conf;

public class X
  public F: int := 0;
end X;

public choice Q
  Non,
  Som(E: X);
end Q;

public class Program
  public static method Main(): int
    var keep: Q := Q.Non;
    do
      using var x := new X();
      x.F := 7;
      keep := Q.Som(x);
    end;
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
