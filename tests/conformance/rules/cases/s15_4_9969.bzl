//! case: s15_4_9969
//! doc: spec
//! section: 15.4
//! title: a generic dictionary literal with a nullable T? value reads a stored int back and null as null
//! rule: the sub-expression right of the colon is the value (type `V`)
//! cites: 15.4, 5.1
//! expect: run
//! output: 3
//!  9
//!  True
//! issue: 10128
//! notes: Harvested from the #10128 review (rev-m75). Written without the review's 200x loop: the base arm printed wrong values or crashed, so stdout decides it.
module Conf;
// trace: the literal stores three entries, so Count is 3. dd["b"] holds t = 9 converted to int?, so the unwrap prints 9. dd["n"] holds null, so the comparison with null is True.

public class Program
  public static method D<T>(t: T): owned Dictionary<string, T?>
    return ["a": t, "n": null, "b": t];
  end D;

  public static method Main()
    using var dd := Program.D<int>(9);
    Console.WriteLine(dd.Count);
    Console.WriteLine(dd["b"]!);
    Console.WriteLine(dd["n"] = null);
  end Main;
end Program;
