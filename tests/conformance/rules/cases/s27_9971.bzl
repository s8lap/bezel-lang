//! case: s27_9971
//! doc: spec
//! section: 27
//! title: a function-typed alias read from a field still calls the lambda after the field is set to null
//! rule: Functions are first-class values: stored, passed, returned, held in fields.
//! cites: 27, 28.9
//! expect: run
//! stdout: 1400
//! notes: Harvested from the #9365 follow-up review (r43-rev-c127-9365-ff, probe q10). A
//!   function-typed local copied from an array element, field or other local keeps the function
//!   value after the source is overwritten, cleared or nulled; t holds the Box field's default
//!   lambda (returns 7): 200*7 = 1400. Printed value only (no leak leg in the corpus runner); a
//!   premature release shows as a crash or a wrong total.
module Conf;

public class Box
  public f: (() -> int)? := lambda() => 7;
end Box;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var arr: Array<(() -> int)?> := new Array<(() -> int)?>();
      arr.Add(lambda() => 2);
      arr.Add(lambda() => 3);
      var bx := new Box();
      var t := bx.f;
      bx.f := null;
      acc := acc + t!();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
