//! case: s22_2_9213
//! doc: spec
//! section: 22.2
//! title: an arrow-bodied generic method returning a literal builds the same array as its block twin
//! rule: When the body is a single expression, `=> expression` replaces the block.
//! cites: 22.2, 15.4, 5.1
//! expect: run
//! output: 2
//!   5
//!   s
//!   2.5
//!   2
//!   0
//! issue: 10095
//! notes: Harvested by R44 h09 from the m64b review probe; verdict traced from the cited sentence.
module Conf;
// trace: An arrow body is `{ return expression; }` (22.2), so each `=> [..]` takes its target owned Array<T?> from the return type (15.4) and converts each element to T? (5.1). A<int>(5): [5, 5], Count 2, element 5. A<string>("s"): [1] = "s". A<double>(2.5): [0] = 2.5. N<int>(): [null, null], Count 2. E<int>(): [], Count 0. Output 2, 5, s, 2.5, 2, 0.

public class Program
  public static method A<T>(t: T): owned Array<T?> => [t, t];
  public static method N<T>(): owned Array<T?> => [null, null];
  public static method E<T>(): owned Array<T?> => [];
  public static method Main(): int
    using var a := Program.A<int>(5);
    using var s := Program.A<string>("s");
    using var d := Program.A<double>(2.5);
    using var n := Program.N<int>();
    using var e := Program.E<int>();
    Console.WriteLine(a.Count);
    Console.WriteLine(a[0]!);
    Console.WriteLine(s[1]!);
    Console.WriteLine(d[0]!);
    Console.WriteLine(n.Count);
    Console.WriteLine(e.Count);
    return 0;
  end Main;
end Program;
