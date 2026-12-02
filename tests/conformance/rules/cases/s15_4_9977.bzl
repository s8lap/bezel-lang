//! case: s15_4_9977
//! doc: spec
//! section: 15.4
//! title: a generic dictionary literal with a nullable T? value reads a stored double back
//! rule: the sub-expression right of the colon is the value (type `V`)
//! cites: 15.4, 5.1
//! expect: run
//! output: 3
//!  2.5
//!  True
//! issue: 10128
//! notes: Harvested from the #10128 review (rev-m75). Same shape at a floating value type.
module Conf;
// trace: Count is 3; dd["b"] holds 2.5 whose shortest rendering is 2.5; dd["n"] is null so the comparison prints True.

public class Program
  public static method D<T>(t: T): owned Dictionary<string, T?>
    return ["a": t, "n": null, "b": t];
  end D;

  public static method Main()
    using var dd := Program.D<double>(2.5);
    Console.WriteLine(dd.Count);
    Console.WriteLine(dd["b"]!);
    Console.WriteLine(dd["n"] = null);
  end Main;
end Program;
