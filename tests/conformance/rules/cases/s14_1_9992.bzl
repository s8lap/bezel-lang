//! case: s14_1_9992
//! doc: spec
//! section: 14.1
//! title: a generic method whose type parameters are listed swapped from its class keeps each type
//! rule: An instantiation of a generic declaration is the constructed type or
//!   constructed member obtained by substituting type arguments for its type
//!   parameters
//! cites: 27.1
//! expect: run
//! stdout: 79600
//! issue: 11102
//! notes: rv-11097 probes/f2_swp_num
module Conf;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;
public record Num(A: long, B: int);
public class R<A, B>
  public scoped F: (A) -> B;
  public constructor(scoped f: (A) -> B) F := f; end constructor;
  public method Go<C>(o: R<B, C>, x: A): C => o.F(this.F(x));
end R;
public class S
  public static method Go<B, A>(o: R<B, A>, x: B): A => o.F(x);
  public static method Lo<B, A>(o: R<B, A>, x: B): A
    var y := o.F(x);
    return y;
  end Lo;
end S;
public class P
  public static method L(s: string?): int => (if s = null then 0 else s!.Length);
  static async method Work(k: int): Task<int>
    var t := 0;
    using var a := new R<Num, long>(lambda(x: Num): long => long(x.B));
    using var b := new R<long, Num>(lambda(x: long): Num => new Num(5000000000L, k));
    var v: Num := new Num(5000000000L, k);
    t := t + int(S.Go<Num, long>(a, v));
    t := t + int(S.Lo<Num, long>(a, new Num(5000000000L, k)));
    var w := S.Go<long, Num>(b, long(k));
    t := t + w.B;
    var z := S.Lo<long, Num>(b, long(k));
    t := t + z.B;
    return t;
  end Work;
  public static async method Main(): Task<int>
    var tot := 0;
    for var k in 0..<200 do tot := tot + await P.Work(k); end for;
    Console.WriteLine(tot);
    return 0;
  end Main;
end P;
