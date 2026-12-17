//! case: s19_3_8504
//! doc: spec
//! section: 19.3
//! title: a range pattern bound that is a narrowed int? local converts to a long scrutinee's type
//! rule: each written bound converts to the scrutinee's type under [§5.1](#sec-implicit-conversions), a constant by its value, and a bound that does not is a compile error at the pattern
//! cites: 19.3, 5.1, 7.4, 22.6
//! expect: run
//! stdout: in
//! issue: 10756
//! notes: Harvested by r47-h5. Verdict from the quoted sentence, hand-traced; green on the r30-c1 tip.
module Conf;
public class Program
  private static method N(f: bool, k: int): int?
    if f then
      return k;
    end;
    return null;
  end N;
  public static method Main()
    var n: int? := Program.N(true, 5);
    if n = null then
      return;
    end;
    var x: long := 3;
    case x of
      0..n => Console.WriteLine("in"),
      _ => Console.WriteLine("out")
    end case;
  end Main;
end Program;
