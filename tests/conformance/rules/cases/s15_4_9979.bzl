//! case: s15_4_9979
//! doc: spec
//! section: 15.4
//! title: an entry written into a literal-built generic dictionary overwrites the stored nullable value
//! rule: the sub-expression right of the colon is the value (type `V`)
//! cites: 15.4, 5.1
//! expect: run
//! output: 3
//!  5
//!  7
//!  True
//! issue: 10128
//! notes: Harvested from the #10128 review (rev-m75). Dictionary indexer-set semantics: stdlib 4.8.
module Conf;
// trace: the literal has keys a and n; the writes replace a (5) and n (7) and add c (null), so Count is 3; the reads print 5, 7 and the null test True.

public class Program
  public static method D<T>(t: T): owned Dictionary<string, T?>
    return ["a": t, "n": null];
  end D;

  public static method Main()
    using var dd := Program.D<int>(9);
    dd["a"] := 5;
    dd["n"] := 7;
    dd["c"] := null;
    Console.WriteLine(dd.Count);
    Console.WriteLine(dd["a"]!);
    Console.WriteLine(dd["n"]!);
    Console.WriteLine(dd["c"] = null);
  end Main;
end Program;
