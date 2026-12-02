//! case: s14_2_9991
//! doc: spec
//! section: 14.2
//! title: a built-in generic that lists the bound's interface still satisfies a stdlib bound
//! rule: **T is a class** that lists I (or any interface extending I) in its inheritance clause
//! cites: 14.2
//! expect: run
//! output: 3
//! issue: 10125
//! notes: Harvested from rev-m76 (c3); an admitting control for the #10125 fix (a stdlib bound is not a user bound).
module Conf;
// trace: Array<T> is declared `class Array<T>: IList<T> and more` (stdlib), and IList<int> extends IEnumerable<int>, so rule 1 holds and F<Array<int>> is admitted; F returns 3.
public class Util
  public method F<T>(x: T): int where T: IEnumerable<int>
    return 3;
  end F;
end Util;
public class Program
  public static method Main(): int
    using var u := new Util();
    var a: Array<int> := [1, 2, 3];
    Console.WriteLine(u.F(a));
    return 0;
  end Main;
end Program;
