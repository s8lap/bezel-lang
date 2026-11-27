//! case: s28_3_9903
//! doc: spec
//! section: 28.3
//! title: an unevaluated right operand of a short-circuit and in a condition produces no temporary
//! rule: `and` and `or` short-circuit: the right operand is not evaluated if the result is determined by the left.
//! cites: 28.3, 17.2
//! expect: run
//! stdout: 190
//! notes: Harvested from the #9530 review (r43-rev-c119-9530-ff2, sc_stale_slot_v1_CRASH). `Probe` passes
//!   `flag = false`, so the right operand `Shape.Named(...).Size() > 0` is never evaluated and no
//!   temporary exists; an intermediate of the series released a stale slot and aborted with a refcount
//!   over-release in a plain build. Trace: Probe contributes 0 for every k. Dirty(k) returns the length of
//!   "zz" + k, 2 plus the digits of k: for k = 0..9 that is 3 each (30); for k = 10..49 it is 4 each (160).
//!   Total 190.
module Conf;

public choice Shape Circle(r: int), Named(n: string);
  public method Size(): int => (case this of Named(n) => n.Length, Circle(r) => r);
end Shape;

public class Program
  public static method Dirty(k: int): int
    var c := Shape.Named("zz" + k.ToString());
    return c.Size();
  end Dirty;

  public static method Probe(k: int, flag: bool): int
    var total := 0;
    if flag and Shape.Named("p" + k.ToString()).Size() > 0 then total := total + 1; end;
    return total;
  end Probe;

  public static method Main()
    var t := 0;
    var i := 0;
    while i < 50 do
      t := t + Program.Dirty(i);
      t := t + Program.Probe(i, false);
      i := i + 1;
    end;
    Console.WriteLine(t);
  end Main;
end Program;
