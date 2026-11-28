//! case: s19_3_9954
//! doc: spec
//! section: 19.3
//! title: a lambda inside a lambda over a string arm binding is admitted
//! rule: for runtime-managed scrutinees (`string`, function values), the binding is a shared reference
//! cites: 19.3, 27.5, 28.9
//! expect: run
//! stdout: 1000
//! issue: 9720
//! notes: Harvested from the #9720 review (r43-rev-c183-9720, q_param_nested_lambda). The inner lambda
//!   returns 5 per call; 1000 over 200 calls.
module Conf;

public class Program
  public static method L(t: string): int
    var k := 0;
    case t of var u => do
      var g := lambda() => do var h := lambda() => u.Length; return h(); end;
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
