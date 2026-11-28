//! case: s19_3_9952
//! doc: spec
//! section: 19.3
//! title: nested case arms over a string parameter, captured by one lambda, are admitted
//! rule: for runtime-managed scrutinees (`string`, function values), the binding is a shared reference
//! cites: 19.3, 27.5, 28.9
//! expect: run
//! stdout: 2000
//! issue: 9720
//! notes: Harvested from the #9720 review (r43-rev-c183-9720, q_nested_param). u and w bind the same
//!   5-character string; each call returns 10, 200 calls give 2000.
module Conf;

public class Program
  public static method L(t: string): int
    var k := 0;
    case t of var u => do
      case t of var w => do var g := lambda() => u.Length + w.Length; k := g(); end
      end case;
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
