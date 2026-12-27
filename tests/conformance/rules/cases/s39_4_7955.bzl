//! case: s39_4_7955
//! doc: spec
//! section: 39.4
//! title: a query over an iterator method's result may be looped over
//! rule: The same holds for an iterator method's result, `Each(xs).Where(p)`.
//! cites: 39.4, 29.3
//! expect: run
//! output: 3
//!   4
//! issue: 11616
module Conf;

public class Program
  static method Each(xs: Array<int>): IEnumerable<int>
    for var x in xs do
      yield return x + 1;
    end for;
  end Each;

  public static method Main()
    using var xs: Array<int> := [1, 2, 3];
    for var y in Each(xs).Where(lambda(i) => i > 2) do
      Console.WriteLine(y);
    end for;
  end Main;
end Program;
