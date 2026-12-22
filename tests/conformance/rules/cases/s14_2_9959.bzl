//! case: s14_2_9959
//! doc: spec
//! section: 14.2
//! title: a bound is met through an alias-named interface listed second, at an alias argument
//! rule: T is a class that lists I (or any interface extending I) in its inheritance clause
//! cites: 14.2, 26.4
//! expect: run
//! output: 2\n2
//! issue: 10979
module Conf;

import System;

interface ICmp<T>
  method Cmp(other: T): int;
end ICmp;
type CD := ICmp<D>;
class D: ICmp<int>, CD
  public method Cmp(other: int): int => 1;
  public method Cmp(other: D): int => 2;
end D;
type DD := D;
class Bx<T>
end Bx;
extension Bx<T> where T: ICmp<T>
  public method Ext(a: T, b: T): int => a.Cmp(b);
end extension;
public class Program
  static method F<T>(x: T, y: T): int where T: ICmp<T> => x.Cmp(y);
  public static method Main(): int
    using var d := new D();
    Console.WriteLine(F<DD>(d, d));
    using var b := new Bx<DD>();
    Console.WriteLine(b.Ext(d, d));
    return 0;
  end Main;
end Program;
