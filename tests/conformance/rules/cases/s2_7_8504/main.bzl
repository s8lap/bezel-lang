//! case: s2_7_8504
//! doc: spec
//! section: 2.7
//! title: a chain that continues the imported module's dotted path resolves against that module
//! rule: match the longest dotted prefix of the chain against an imported module's full name** (or the current module's). The remainder then resolves against that module's public declarations, continuing as in rule 1.
//! cites: 2.7
//! expect: run
//! stdout: 2
//! issue: 10741
//! notes: Harvested by r47-h5. Verdict from the quoted sentence, hand-traced; green on the r30-c1 tip (multi-module: lib.bzl is the dependency).
module App;
import A.B;
public class Program
  public static method Main()
    var c := A.B.Col.Green;
    var n := 0;
    case c of
      A.B.Col.Green => n := 2,
      A.B.Col.Red => n := 1
    end case;
    Console.WriteLine(n);
  end Main;
end Program;
