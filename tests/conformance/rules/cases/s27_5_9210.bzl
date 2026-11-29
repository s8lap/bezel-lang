//! case: s27_5_9210
//! doc: spec
//! section: 27.5
//! title: the stored-closure total survives a Set<Box> literal call argument, GetHashCode replacing the field
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa.
//! cites: 27.5, 15.4, stdlib 4.10
//! expect: run
//! output: 700
//! notes: Harvested from the #9867 review (r43-rev-c283b-9867, probe
//!   s8_set_lit_call_arg_unknown_target). The probe printed only the total and so could only
//!   show the use-after-free under a sanitizer; the corpus runner has no sanitizer, so the case
//!   pins the stdout total of the same program (the control for the lowering).
module Conf;
public class Box
  public F: () -> int := lambda() => 0;
  public Q: int := 0;
  public override method Equals(other: Object?): bool
    return Object.ReferenceEquals(this, other);
  end Equals;
  public override method GetHashCode(): int
    F := lambda() => 7;
    return 1;
  end GetHashCode;
  public method TakeSet(s: Set<Box>): int
    return 1;
  end TakeSet;
  public method Use(n: int, o: Box): int
    var x := n;
    x := x + 1;
    F := lambda() => x + 10;
    var me := this; x := x + TakeSet([me, o]) - 1;
    x := x + 1;
    return x;
  end Use;
end Box;
public class Program
  public static method Main(): int
    var total := 0;
    var b := new Box();
    var c := new Box();
    for var j in 0 ..< 200 do
      total := total + b.Use(j mod 4, c);
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
