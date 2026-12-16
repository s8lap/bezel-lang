//! case: s2_7_6101
//! doc: spec
//! section: 2.7
//! title: a pattern head naming an unambiguously imported bare type resolves
//! rule: then unambiguous imported bare names (per
//! cites: 2.7, 2.2, 19.3
//! expect: run
//! stdout: 2
//! notes: Pins #10668 (pattern head, imported bare name arm).
module App;
import Lib;
public class Program
  public static method Main()
    var c := Lib.U.MkC();
    var n := 0;
    case c of
      Col.Green => n := 2
    end case;
    Console.WriteLine(n);
  end Main;
end Program;
