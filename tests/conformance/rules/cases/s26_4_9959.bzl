//! case: s26_4_9959
//! doc: spec
//! section: 26.4
//! title: a block bound naming an interface at another type argument does not apply to the receiver
//! rule: with block-level `where` clauses satisfied by the arguments inferred from the receiver
//! cites: 26.4, 26.5, 14.2
//! expect: reject
//! diagnostic: Ext
//! issue: 10969
module Conf;

import System;

interface IG<T>
  method G(): T;
end IG;
class Z: IG<int>
  public method G(): int => 5;
end Z;
class P2<K, V>
end P2;
extension P2<K, V> where V: IG<K>
  public method Ext(a: V): K => a.G();
end extension;
public class Program
  public static method Main(): int
    using var z := new Z();
    using var b := new P2<string, Z>();
    Console.WriteLine(b.Ext(z).Length);
    return 0;
  end Main;
end Program;
