//! case: s19_3_8507
//! doc: spec
//! section: 19.3
//! title: a range pattern bound whose type is a nullable int is a compile error at the pattern
//! rule: each written bound converts to the scrutinee's type under [§5.1](#sec-implicit-conversions), a constant by its value, and a bound that does not is a compile error at the pattern
//! cites: 19.3, 5.1
//! expect: reject
//! diagnostic: bound
//! issue: 10756
//! notes: Harvested by r47-h5. Verdict from the quoted sentence, hand-traced; green on the r30-c1 tip.
module Conf;
public class Program
  private static method N(): int?
    return 5;
  end N;
  public static method Main()
    var x := 3;
    case x of
      0..Program.N() => Console.WriteLine("in"),
      _ => Console.WriteLine("out")
    end case;
  end Main;
end Program;
