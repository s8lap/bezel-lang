//! case: s3_2_9973
//! doc: spec
//! section: 3.2
//! title: two function-typed aliases of one array element survive nulling the source and one alias
//! rule: A **reference type** is shared on assignment; multiple variables may refer to the same
//!   heap-allocated object.
//! cites: 3.2, 27, 28.9
//! expect: run
//! stdout: 400
//! notes: Harvested from the #9365 follow-up review (r43-rev-c127-9365-ff, probe q25). A
//!   function-typed local copied from an array element, field or other local keeps the function
//!   value after the source is overwritten, cleared or nulled; u still holds arr[0]'s lambda
//!   (returns 2): 400. Printed value only (no leak leg in the corpus runner); a premature release
//!   shows as a crash or a wrong total.
module Conf;

public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var arr: Array<(() -> int)?> := new Array<(() -> int)?>();
      arr.Add(lambda() => 2);
      arr.Add(lambda() => 3);
      var g := arr[0];
      var t := g;
      var u := g;
      g := null;
      t := null;
      arr.Clear();
      acc := acc + u!();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
