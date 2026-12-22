//! case: s26_4_9957
//! doc: spec
//! section: 26.4
//! title: a block bound reached through a type-parameter chain applies over a competing Object block
//! rule: with block-level `where` clauses satisfied by the arguments inferred from the receiver
//! cites: 26.4, 14.2
//! expect: run
//! output: 9
module Conf;

import System;

interface IK<T>
  method S(): T;
end IK;
class B: IK<B>
  public method S(): B => this;
end B;
class D: B
end D;
class P2<K, V>
end P2;
extension P2<K, V> where V: IK<K>
  public method Ext(a: V): int => 9;
end extension;
extension Object
  public method Ext(a: Object): int => 4;
end extension;
public class Program
  static method H<T, U>(x: T, b: P2<U, T>): int where T: U where U: IK<U> => b.Ext(x);
  public static method Main(): int
    using var d := new D();
    using var b := new P2<B, D>();
    Console.WriteLine(H<D, B>(d, b));
    return 0;
  end Main;
end Program;
