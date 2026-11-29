//! case: s27_5_9207
//! doc: spec
//! section: 27.5
//! title: a field-stored closure reads the captured local's current value, then a Dictionary<Box, int> literal
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa.
//! cites: 27.5, 15.4, stdlib 4.8
//! expect: run
//! output: 700
//!   2500
//! notes: Harvested from the #9867 review (r43-rev-c283b-9867, probe
//!   r3o_dict_literal_key_hash_opaque_frame). The probe printed only the total and so could
//!   only show the use-after-free under a sanitizer; the corpus runner has no sanitizer, so the
//!   case pins the stdout total of the same program (the control for the lowering).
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
  public method Use(n: int, o: Box): int
    var x := n;
    x := x + 1;
    F := lambda() => x + 10;
    var me := this; var q := F(); var d: Dictionary<Box, int> := [me: 1]; x := x + d.Count - 1; Q := Q + q;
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
    Console.WriteLine($"{b.Q}");
    return 0;
  end Main;
end Program;
