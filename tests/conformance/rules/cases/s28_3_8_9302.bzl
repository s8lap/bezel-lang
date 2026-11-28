//! case: s28_3_8_9302
//! doc: spec
//! section: 28.3.8
//! title: a lambda assigning one captured int from another leaves value-typed bindings borrow-free
//! rule: a captured value that carries no borrow
//! cites: 27.5, 3.6
//! expect: run
//! stdout: 1000
//! notes: Harvested from the #9859 / #9865 review (r43-rev-c280-9859, probe
//!   a08b_value_typed_b_assign_in_lambda). n and m are ints: a captured value that carries no borrow
//!   contributes nothing to a source set, so the lambda's write n := m creates no borrow state and the
//!   later n := 5 is plain. n ends as 5 each iteration: 200 x 5 = 1000.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Holder
  public owned cur: Pt?;
  public constructor() this.cur := null; end constructor;
end Holder;

public class Program
  public static method Main(): int
    var sum := 0;
    var i := 0;
    while i < 200 do
      var m := 3;
      var n := 0;
      var f := lambda() => do n := m; end;
      f();
      n := 5;
      sum += n;
      i += 1;
    end;
    Console.WriteLine(sum.ToString());
    return 0;
  end Main;
end Program;
