//! case: s2_7_6106
//! doc: spec
//! section: 2.7
//! title: an expression chain continuing the imported module path resolves
//! rule: **Otherwise, match the longest dotted prefix of the chain against an imported module's
//!   full name** (or the current module's). The remainder then resolves against that module's
//!   public declarations
//! cites: 2.7
//! expect: run
//! stdout: 1
//! notes: Admitting twin for the #10638 rejection below.
module App;
import A.B;
public class Program
  public static method Main()
    var c := A.B.Color.Red;
    if c = A.B.Color.Red then
      Console.WriteLine("1");
    end if;
  end Main;
end Program;
