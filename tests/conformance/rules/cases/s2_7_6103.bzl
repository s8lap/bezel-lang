//! case: s2_7_6103
//! doc: spec
//! section: 2.7
//! title: a pattern head naming the current module by its dotted name resolves
//! rule: **Otherwise, match the longest dotted prefix of the chain against an imported module's
//!   full name** (or the current module's). The remainder then resolves against that module's
//!   public declarations
//! cites: 2.7, 19.3
//! expect: run
//! stdout: 2
//! notes: Pins #10668 (the current module is a module name too).
module A.B;
public enum Col Red, Green; end Col;
public class Program
  public static method Main()
    var c := A.B.Col.Green;
    var n := 0;
    case c of
      A.B.Col.Green => n := 2
    end case;
    Console.WriteLine(n);
  end Main;
end Program;
