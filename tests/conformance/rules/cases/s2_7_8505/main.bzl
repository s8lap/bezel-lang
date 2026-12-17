//! case: s2_7_8505
//! doc: spec
//! section: 2.7
//! title: a local named like an imported module resolves as the local, local scope first
//! rule: local scope, then the enclosing type's accessible members **in the position given below**, then the current module's declarations, then unambiguous imported bare names (per [§2.2](#sec-imports)'s collision rule), then import aliases.
//! cites: 2.7
//! expect: run
//! stdout: 5
//! issue: 10741
//! notes: Harvested by r47-h5. Verdict from the quoted sentence, hand-traced; green on the r30-c1 tip (multi-module: lib.bzl is the dependency).
module App;
import A;
public class Program
  public static method Main()
    var A := 5;
    Console.WriteLine(A.ToString());
  end Main;
end Program;
