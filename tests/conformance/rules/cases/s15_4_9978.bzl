//! case: s15_4_9978
//! doc: spec
//! section: 15.4
//! title: a generic dictionary literal with a nullable T? value reads a stored record back
//! rule: the sub-expression right of the colon is the value (type `V`)
//! cites: 15.4, 5.1
//! expect: run
//! output: 3
//!  3
//!  True
//! issue: 10128
//! notes: Harvested from the #10128 review (rev-m75). The review's probe used a body record with declared fields; a positional record is used here.
module Conf;
// trace: Count is 3; dd["b"] holds Pt(3, 4), so the unwrapped X is 3; dd["n"] is null, so True.

public record Pt(X: int, Y: int);

public class Program
  public static method D<T>(t: T): owned Dictionary<string, T?>
    return ["a": t, "n": null, "b": t];
  end D;

  public static method Main()
    using var dd := Program.D<Pt>(new Pt(3, 4));
    Console.WriteLine(dd.Count);
    Console.WriteLine(dd["b"]!.X);
    Console.WriteLine(dd["n"] = null);
  end Main;
end Program;
