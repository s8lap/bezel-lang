//! case: s2_7_0045
//! doc: spec
//! section: 2.7
//! title: a parameter named like its type is a value, so the chain is member access
//! rule: If it resolves to a *value* (a local, field, or property), the chain is member access.
//! cites: 2.7, 26.5
//! expect: run
//! stdout: 10
//! notes: Admitting boundary for the #9915 fix (twin of s26_5_0075) (rev-m05m08, probe a04_param_named_like_type). 2.7 rule 1
//!   resolves the leftmost segment local scope first, and the table ranks the enclosing members last at a
//!   chain head. The parameter `Box` is in local scope, so `Box.field` is a member access on the value
//!   and is not the type-name read s26_5_0075 rejects. Trace. `b.field := 9`, `Use(b)` adds 1 through the
//!   parameter and returns 10.
module Conf;

public class Box
  public field: int;
end Box;

public class Program
  private static method Use(Box: Box): int
    Box.field := Box.field + 1;
    return Box.field;
  end Use;

  public static method Main()
    var b := new Box();
    b.field := 9;
    Console.WriteLine(Use(b));
  end Main;
end Program;
