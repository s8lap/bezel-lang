//! case: s22_5_9939
//! doc: spec
//! section: 22.5
//! title: named arguments at a generic method with defaulted parameters bind by name, omitted ones default
//! rule: Named arguments may appear in any order after positional arguments.
//! cites: 22.5, 14.5
//! expect: run
//! output: 3:2.5:9
//!   5:q:3
//!   3:1.25:1
//!   4:1.5:2
//!   4:True:8
//! issue: 9328
//! notes: Harvested from the rev-m38 (#9328) review (probe p02; written fresh from 22.5)
module Conf;
// trace: D(k := 3, x := 2.5): n defaults 9: "3:2.5:9". D(n := 3, x := "q"): k defaults 5: "5:q:3". D(k := 3, n := 1, x := 1.25): "3:1.25:1".
// trace: E(x := 1.5, a := 4): b defaults 2: "4:1.5:2". E(b := 8, x := true, a := 4): "4:True:8".

public class G
  public static method D<T>(x: T, n: int := 9, k: int := 5): string
    return k.ToString() + ":" + x.ToString() + ":" + n.ToString();
  end D;
  public static method E<T>(a: int, x: T, b: int := 2): string
    return a.ToString() + ":" + x.ToString() + ":" + b.ToString();
  end E;
end G;

public class Program
  public static method Main()
    Console.WriteLine(G.D(k := 3, x := 2.5));
    Console.WriteLine(G.D(n := 3, x := "q"));
    Console.WriteLine(G.D(k := 3, n := 1, x := 1.25));
    Console.WriteLine(G.E(x := 1.5, a := 4));
    Console.WriteLine(G.E(b := 8, x := true, a := 4));
  end Main;
end Program;
