//! case: s27_5_9202
//! doc: spec
//! section: 27.5
//! title: a field-stored closure still sees its captured local after an Array<Box> literal of two borrows
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa.
//! cites: 27.5, 15.4
//! expect: run
//! output: 700
//!   15
//! notes: Harvested from the #9867 review (r43-rev-c283b-9867, probe c4_array_box_literal_eqprint).
//!   The probe printed only the total and so could only show the use-after-free under a
//!   sanitizer; the corpus run reads the field closure back after the loop (`b.F()`), which a
//!   stale environment would answer wrongly or crash on.
module Conf;
public class Box
  public F: () -> int := lambda() => 0;
  public Q: int := 0;
  public method Use(n: int, o: Box): int
    var x := n;
    x := x + 1;
    F := lambda() => x + 10;
    var me := this; var arr: Array<Box> := [me, o]; x := x + arr.Count - 2;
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
    Console.WriteLine($"{b.F()}");
    return 0;
  end Main;
end Program;
