//! case: s19_3_9956
//! doc: spec
//! section: 19.3
//! title: a stored lambda and then a called lambda over one string arm binding are admitted
//! rule: for runtime-managed scrutinees (`string`, function values), the binding is a shared reference
//! cites: 19.3, 27.5, 28.9
//! expect: run
//! stdout: 1000
//! issue: 9720
//! notes: Harvested from the #9720 review (r43-rev-c183-9720, q_param_esc_first). g() returns 5 per call,
//!   1000 in all; each stored closure returns 5 - 5 = 0 after the loop. The stored closure keeps its
//!   own reference to the string, so it stays valid after L returns.
module Conf;

public class Program
  public static method L(t: string, fs: Array<() -> int>): int
    var k := 0;
    case t of var u => do
      fs.Add(lambda() => u.Length - 5);
      var g := lambda() => u.Length;
      k := g();
    end
    end case;
    return k;
  end L;
  public static method Main()
    var fs := new Array<() -> int>();
    var i := 0;
    var total := 0;
    while i < 200 do
      var s := "p" + (i + 1000).ToString();
      total := total + Program.L(s, fs);
      i := i + 1;
    end;
    for var f in fs do total := total + f(); end;
    Console.WriteLine(total);
  end Main;
end Program;
