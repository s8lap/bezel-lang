//! case: s39_4_7957
//! doc: spec
//! section: 39.4
//! title: an enumerator of an iterator call takes the iterable over
//! rule: and `using var e := Each(xs).GetEnumerator();` has the source `xs`
//! cites: 39.4, 38.2, 29.1
//! expect: run
//! output: 2
//!   3
//! issue: 11616
module Conf;

public class Program
  static method Each(xs: Array<int>): IEnumerable<int>
    for var x in xs do
      yield return x + 1;
    end for;
  end Each;

  public static method Main()
    using var xs: Array<int> := [1, 2];
    using var e := Each(xs).GetEnumerator();
    while e.MoveNext() do
      Console.WriteLine(e.Current);
    end;
  end Main;
end Program;
