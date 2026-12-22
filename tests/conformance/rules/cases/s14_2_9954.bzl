//! case: s14_2_9954
//! doc: spec
//! section: 14.2
//! title: a class meets the self bound listed second, with methods inherited from a generic base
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
class X
end X;
class B<S>
  public method Cmp(other: X): int => 1;
  public method Cmp(other: S): int => 2;
end B;
class D: B<D>, ICmp<X>, ICmp<D>
end D;
public class Program
  static method F<T>(x: T, y: T): int where T: ICmp<T> => x.Cmp(y);
  public static method Main(): int
    using var d := new D();
    Console.WriteLine(F(d, d));
    return 0;
  end Main;
end Program;
