//! case: s22_2_9212
//! doc: spec
//! section: 22.2
//! title: a block-bodied generic method returning a literal at Array<T?> builds the one-element array
//! rule: When the body is a single expression, `=> expression` replaces the block.
//! cites: 22.2, 15.4, 5.1
//! expect: run
//! output: 1
//!   s
//! issue: 10095
//! notes: Harvested by R44 h09 from the m64a review probe; verdict traced from the cited sentence.
module Conf;
// trace: C<string>("s"): return [t] with target owned Array<string?>; the element t of type string converts to string? (5.1). The array has Count 1 and element "s". Output 1, s. This is the block spelling that the arrow body (case m64b) must match.

public class Program
  public static method C<T>(t: T): owned Array<T?>
    return [t];
  end C;
  public static method Main(): int
    using var y := Program.C<string>("s");
    Console.WriteLine(y.Count);
    Console.WriteLine(y[0]!);
    return 0;
  end Main;
end Program;
