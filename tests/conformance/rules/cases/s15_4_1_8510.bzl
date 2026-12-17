//! case: s15_4_1_8510
//! doc: spec
//! section: 15.4.1
//! title: a borrowing-form sequence-literal factory receives each element converted to the element type
//! rule: Each `ei` is type-checked against `U`, must be implicitly convertible to it
//! cites: 15.4.1, 5.1
//! expect: run
//! output: True
//!   True
//! issue: 10765
//! notes: Harvested by r47-h5. Verdict from the quoted sentence, hand-traced; green on the r30-c1 tip.
module Conf;
public class Pair: ICollectionLiteralTarget<Pair, double>
  public first: double;
  public second: double;

  public constructor(a: double, b: double)
    first := a;
    second := b;
  end constructor;

  public static method FromCollectionLiteral(elements: ReadOnlyArraySpan<double>): owned Pair
    return new Pair(elements[0], elements[1]);
  end FromCollectionLiteral;
end Pair;

public class Program
  public static method Main()
    using var p: Pair := [5000000000L, 4];
    Console.WriteLine(p.first = 5000000000.0);
    Console.WriteLine(p.second = 4.0);
  end Main;
end Program;
