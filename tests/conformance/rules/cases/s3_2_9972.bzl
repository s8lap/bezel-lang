//! case: s3_2_9972
//! doc: spec
//! section: 3.2
//! title: a function-typed alias taken before its source is reassigned keeps the old lambda
//! rule: A **reference type** is shared on assignment; multiple variables may refer to the same
//!   heap-allocated object.
//! cites: 3.2, 27, 28.9
//! expect: run
//! stdout: 1600
//! notes: Harvested from the #9365 follow-up review (r43-rev-c127-9365-ff, probe q17). A
//!   function-typed local copied from an array element, field or other local keeps the function
//!   value after the source is overwritten, cleared or nulled; g is reassigned to the lambda
//!   returning 8 before t := g; later g := arr[1] and Clear leave t at 8: 200*8 = 1600. Printed
//!   value only (no leak leg in the corpus runner); a premature release shows as a crash or a wrong
//!   total.
module Conf;

public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var arr: Array<(() -> int)?> := new Array<(() -> int)?>();
      arr.Add(lambda() => 2);
      arr.Add(lambda() => 3);
      var g: (() -> int)? := arr[0];
      g := lambda() => 8;
      var t := g;
      g := arr[1];
      arr.Clear();
      acc := acc + t!();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
