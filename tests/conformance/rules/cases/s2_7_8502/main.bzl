//! case: s2_7_8502
//! doc: spec
//! section: 2.7
//! title: an imported module's exact name is usable as a qualifier of a public declaration
//! rule: match the longest dotted prefix of the chain against an imported module's full name** (or the current module's). The remainder then resolves against that module's public declarations, continuing as in rule 1.
//! cites: 2.7
//! expect: run
//! stdout: 7
//! issue: 10741
//! notes: Harvested by r47-h5. Verdict from the quoted sentence, hand-traced; green on the r30-c1 tip (multi-module: lib.bzl is the dependency).
module App;
import A;
public class Program
  public static method Main()
    Console.WriteLine(A.U.MkC());
  end Main;
end Program;
