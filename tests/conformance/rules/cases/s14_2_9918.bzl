//! case: s14_2_9918
//! doc: spec
//! section: 14.2
//! title: a choice listing an interface at int and at itself meets a block bound at itself
//! rule: T is a choice ([§35](#sec-choices)) that lists I
//! cites: 14.2, 26.4
//! expect: run
//! output: 2
//! issue: 11083
module Conf;

import System;

interface IQ<T>
  method Q(o: T): int;
end IQ;
choice CC: IQ<int>, IQ<CC>
  One(N: int),
  Two;
  public method Q(o: int): int => 1;
  public method Q(o: CC): int => 2;
end CC;
class Bx<T>
end Bx;
extension Bx<T> where T: IQ<T>
  public method Ext(a: T): int => a.Q(a);
end extension;
public class Program
  public static method Main(): int
    using var b := new Bx<CC>();
    var c := CC.Two;
    Console.WriteLine(b.Ext(c));
    return 0;
  end Main;
end Program;
