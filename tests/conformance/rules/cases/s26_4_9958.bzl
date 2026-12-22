//! case: s26_4_9958
//! doc: spec
//! section: 26.4
//! title: a self bound on a block is not met by a parameter whose class bound gives the interface at the base
//! rule: A `where` clause on the block constrains which instantiations of the extended type the extension applies to
//! cites: 26.4, 14.2
//! expect: reject
//! diagnostic: Ext
//! issue: 10969
module Conf;

import System;

interface IK<T>
  method S(): T;
end IK;
class B: IK<B>
  public method S(): B => this;
end B;
class D: B
  public Z: long := 5;
end D;
class Bx<T>
end Bx;
extension Bx<T> where T: IK<T>
  public method Ext(a: T): T => a.S();
end extension;
public class Program
  static method H<Q>(x: Q, b: Bx<Q>): Q where Q: B => b.Ext(x);
  public static method Main(): int
    using var d := new D();
    using var b := new Bx<D>();
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
