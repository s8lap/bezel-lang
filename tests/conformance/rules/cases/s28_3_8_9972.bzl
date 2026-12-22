//! case: s28_3_8_9972
//! doc: spec
//! section: 28.3.8
//! title: a pattern binding of a scope-bound local cannot be assigned to an outer local
//! rule: A borrow may not be assigned to a local whose scope strictly encloses the borrow's
//!   source's scope
//! cites: 28.3, 19.3
//! expect: reject
//! diagnostic: outlive
//! issue: 10909
//! notes: Harvested from the #10909 issue repro (rv-10003).
module Conf;

public class X
  public F: int := 0;
end X;

public class Program
  public static method Main(): int
    var keep: X? := null;
    do
      using var x := new X();
      x.F := 7;
      case x of
        var m: X => do keep := m; end,
      end case;
    end;
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
