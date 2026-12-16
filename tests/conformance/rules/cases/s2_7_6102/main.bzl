//! case: s2_7_6102
//! doc: spec
//! section: 2.7
//! title: a pattern whose chain continues the imported module path resolves
//! rule: **Otherwise, match the longest dotted prefix of the chain against an imported module's
//!   full name** (or the current module's). The remainder then resolves against that module's
//!   public declarations
//! cites: 2.7, 19.3
//! expect: run
//! stdout: 1
//! notes: Pins #10668 (pattern head continues a dotted module path).
module App;
import A.B;
public class Program
  public static method Main()
    var c := A.B.Color.Red;
    var n := 0;
    case c of
      A.B.Color.Red => n := 1
    end case;
    Console.WriteLine(n);
  end Main;
end Program;
