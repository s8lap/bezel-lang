//! case: s28_3_8_9974
//! doc: spec
//! section: 28.3.8
//! title: a record update holding a scope-bound local cannot be assigned to an outer local
//! rule: A borrow may not be assigned to a local whose scope strictly encloses the borrow's
//!   source's scope
//! cites: 28.3, 9.5, 9.7
//! expect: reject
//! diagnostic: outlive
//! issue: 10909
//! notes: Harvested from the #10909 issue repro (rv-10003).
module Conf;

public class X
  public F: int := 0;
end X;

public record R(E: X?, N: int);

public class Program
  public static method Main(): int
    var keep: R := new R(null, 1);
    do
      using var x := new X();
      x.F := 7;
      keep := keep with(E := x);
    end;
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
