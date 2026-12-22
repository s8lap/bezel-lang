//! case: s26_4_9956
//! doc: spec
//! section: 26.4
//! title: a block whose two parameters are tied by where clauses applies when both hold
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
extension P2<K, V> where V: K where K: IK<K>
  public method Ext(a: V): int => 9;
end extension;
public class Program
  public static method Main(): int
    using var d := new D();
    using var b := new P2<B, D>();
    Console.WriteLine(b.Ext(d));
    return 0;
  end Main;
end Program;
