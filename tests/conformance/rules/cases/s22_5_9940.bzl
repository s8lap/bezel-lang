//! case: s22_5_9940
//! doc: spec
//! section: 22.5
//! title: a named argument selects between two generic overloads by the parameter name it binds
//! rule: Named arguments may appear in any order after positional arguments.
//! cites: 22.5, 22.6, 14.5
//! expect: run
//! output: int:2.5/7
//!   str:2.5/w
//!   str:True/w
//! issue: 9328
//! notes: Harvested from the rev-m38 (#9328) review (probe p03; written fresh from 22.5 and 22.6 stage 1
//!   (named-argument binding filters the candidates before inference))
module Conf;
// trace: Only the first O has a parameter named n, only the second has s. O(n := 7, x := 2.5) binds the first: "int:2.5/7".
// trace: O(s := "w", x := 2.5) binds the second: "str:2.5/w". O(s := "w", x := true): "str:True/w".

public class G
  public static method O<T>(x: T, n: int): string
    return "int:" + x.ToString() + "/" + n.ToString();
  end O;
  public static method O<T>(x: T, s: string): string
    return "str:" + x.ToString() + "/" + s;
  end O;
end G;

public class Program
  public static method Main()
    Console.WriteLine(G.O(n := 7, x := 2.5));
    Console.WriteLine(G.O(s := "w", x := 2.5));
    Console.WriteLine(G.O(s := "w", x := true));
  end Main;
end Program;
