//! case: s27_5_9990
//! doc: spec
//! section: 27.5
//! title: a lambda over a string arm binding sees a later reassignment of that binding
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa.
//! cites: 27.5, 19.3, 28.9
//! expect: run
//! stdout: 1200
//! issue: 9720
//! notes: Harvested from the #9720 review (r43-rev-c183-9720, q_param_reassign). The lambda captures the
//!   variable, not a copy, so g() reads the reassigned 6-character string: 6 per call, 1200 over 200
//!   calls. The binding is a string arm binding as in 19.3 and is reassigned after capture.
module Conf;

public class Program
  public static method L(t: string): int
    var k := 0;
    case t of var u => do
      var g := lambda() => u.Length;
      u := u + "x";
      k := g();
    end
    end case;
    return k;
  end L;
  public static method Main()
    var i := 0;
    var total := 0;
    while i < 200 do
      var s := "p" + (i + 1000).ToString();
      total := total + Program.L(s);
      i := i + 1;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
