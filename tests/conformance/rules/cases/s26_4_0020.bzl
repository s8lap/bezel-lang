//! case: s26_4_0020
//! doc: spec
//! section: 26.4
//! title: a generic caller whose names collide with a permuted block's binds the block by position
//! rule: each bare single-segment non-nullable identifier introduces a fresh block-level type parameter
//! cites: 26.5, 14.5
//! expect: run
//! output: hello
//!   9
//!   hello
//!   9
//! notes: Harvested from rev-c59 (#10151); the generic caller's K and V are the same names as the block's with the roles swapped. Rewritten without printing inside the extension body.
module Conf;
// trace: Block head Pair<V,K> binds block V to the receiver's first argument and block K to its second, independent of any other declaration's names. Use<int,string>(p): p: Pair<int,string> so block K = string; F() = b = hello, returned as V = string. Use<string,long>(q): b = 9L, V = long. Use2<int,string>(p): p: Pair<int,string>, FG() = F() = hello = K. Use2<string,long>(q): 9.
class Pair<K, V>
  public a: K;
  public b: V;

  public constructor(x: K, y: V)
    a := x;
    b := y;
  end constructor;
end Pair;

extension Pair<V, K>
  public method F(): K => this.b;
  public method FG(): K => this.F();
end;

class U
  public static method Use<K, V>(p: Pair<K, V>): V => p.F();
  public static method Use2<V, K>(p: Pair<V, K>): K => p.FG();
end U;

class C
  public static method Main(): int
    using var p := new Pair<int, string>(4, "hello");
    using var q := new Pair<string, long>("w", 9L);
    Console.WriteLine(U.Use<int, string>(p));
    Console.WriteLine(U.Use<string, long>(q));
    Console.WriteLine(U.Use2<int, string>(p));
    Console.WriteLine(U.Use2<string, long>(q));
    return 0;
  end Main;
end C;
