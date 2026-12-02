//! case: s22_2_9214
//! doc: spec
//! section: 22.2
//! title: an arrow-bodied generic method returning a literal at Array<T> needs no element conversion
//! rule: When the body is a single expression, `=> expression` replaces the block.
//! cites: 22.2, 15.4, 5.1
//! expect: run
//! output: 1
//!   5
//! issue: 10095
//! notes: Harvested by R44 h09 from the m64c review probe; verdict traced from the cited sentence.
module Conf;
// trace: N<int>(5): `=> [t]` is `return [t];` at owned Array<int>; the element int at int is the identity conversion. Count 1, element 5. Output 1, 5.

public class Program
  public static method N<T>(t: T): owned Array<T> => [t];
  public static method Main(): int
    using var y := Program.N<int>(5);
    Console.WriteLine(y.Count);
    Console.WriteLine(y[0]);
    return 0;
  end Main;
end Program;
