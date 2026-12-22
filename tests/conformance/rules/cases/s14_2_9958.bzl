//! case: s14_2_9958
//! doc: spec
//! section: 14.2
//! title: a generic class listing its own closed instantiation second meets the self bound
//! rule: T is a class that lists I (or any interface extending I) in its inheritance clause
//! cites: 14.2, 11.1
//! expect: run
//! output: 2
//! issue: 10979
module Conf;

import System;

interface ICmp<T>
  method Cmp(other: T): int;
end ICmp;
class P<X, Y>: ICmp<X>, ICmp<P<X, Y>>
  public method Cmp(other: X): int => 1;
  public method Cmp(other: P<X, Y>): int => 2;
end P;
type PI := P<int, string>;
public class Program
  static method F<T>(x: T, y: T): int where T: ICmp<T> => x.Cmp(y);
  public static method Main(): int
    using var d := new P<int, string>();
    Console.WriteLine(F<PI>(d, d));
    return 0;
  end Main;
end Program;
