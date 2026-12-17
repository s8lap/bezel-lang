//! case: s2_7_8501
//! doc: spec
//! section: 2.7
//! title: the exact name of an imported module in a value position is an unresolved identifier
//! rule: local scope, then the enclosing type's accessible members **in the position given below**, then the current module's declarations, then unambiguous imported bare names (per [§2.2](#sec-imports)'s collision rule), then import aliases.
//! cites: 2.7, 2.2
//! expect: reject
//! diagnostic: unresolved identifier
//! issue: 10741
//! notes: Harvested by r47-h5. Verdict from the quoted sentence, hand-traced; green on the r30-c1 tip (multi-module: lib.bzl is the dependency).
module App;
import A;
public class Program
  public static method Main()
    var c := A;
    Console.WriteLine(c.ToString());
  end Main;
end Program;
