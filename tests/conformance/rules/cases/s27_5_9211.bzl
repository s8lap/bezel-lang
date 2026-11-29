//! case: s27_5_9211
//! doc: spec
//! section: 27.5
//! title: in an async method the stored-closure total survives a Dictionary<Box, int> await operand
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa.
//! cites: 27.5, 15.4, 30.2
//! expect: run
//! output: 700
//! notes: Harvested from the #9867 review (r43-rev-c283b-9867, probe s7_dict_lit_await_operand). The
//!   probe printed only the total and so could only show the use-after-free under a sanitizer;
//!   the corpus runner has no sanitizer, so the case pins the stdout total of the same program
//!   (the control for the lowering).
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
  public async method TakeA(d: Dictionary<Box, int>): Task<int>
    return 1;
  end TakeA;
  public async method Use(n: int, o: Box): Task<int>
    var x := n;
    x := x + 1;
    F := lambda() => x + 10;
    var me := this; x := x + await TakeA([me: 1, o: 2]) - 1;
    x := x + 1;
    return x;
  end Use;
end Box;
public class Program
  public static async method Main(): Task<int>
    var total := 0;
    var b := new Box();
    var c := new Box();
    for var j in 0 ..< 200 do
      total := total + await b.Use(j mod 4, c);
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
