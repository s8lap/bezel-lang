//! case: s2_7_8503
//! doc: spec
//! section: 2.7
//! title: an import alias qualifies a public declaration of the aliased module
//! rule: The alias is an additional *qualifier*, not a rename
//! cites: 2.2, 2.7
//! expect: run
//! stdout: 7
//! issue: 10741
//! notes: Harvested by r47-h5. Verdict from the quoted sentence, hand-traced; green on the r30-c1 tip (multi-module: lib.bzl is the dependency).
module App;
import A as B;
public class Program
  public static method Main()
    Console.WriteLine(B.U.MkC());
  end Main;
end Program;
