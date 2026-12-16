//! case: s2_7_6105
//! doc: spec
//! section: 2.7
//! title: a pattern head naming an imported module by its full name resolves
//! rule: **Otherwise, match the longest dotted prefix of the chain against an imported module's
//!   full name** (or the current module's). The remainder then resolves against that module's
//!   public declarations
//! cites: 2.7, 19.3
//! expect: run
//! stdout: 2
//! notes: Control for #10668 (module-qualified pattern head).
module App;
import Lib;
public class Program
  public static method Main()
    var c := Lib.U.MkC();
    var n := 0;
    case c of
      Lib.Col.Green => n := 2
    end case;
    Console.WriteLine(n);
  end Main;
end Program;
