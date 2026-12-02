//! case: s5_1_9943
//! doc: spec
//! section: 5.1
//! title: an explicit type argument B at an A-typed argument is rejected
//! rule: **a type parameter to an interface or class its constraints guarantee
//! cites: 5.1, 14.5, 3.6
//! expect: reject
//! diagnostic: not implicitly convertible
//! issue: 8808
//! notes: Harvested by R44 h09 from the m46b review probe; verdict traced from the cited sentence.
module Conf;
// trace: In F<A, B>(a: A, b: B): B, `Util.G<B>(a)` supplies B as T, so the parameter x has type B and the argument is the A-typed a. A is unconstrained, so no row converts A to B. The return slot B is satisfied by G<B>'s result (identity).

public class Util
  public static method G<T>(x: T): T => x;
  public static method F<A, B>(a: A, b: B): B => Util.G<B>(a);
end Util;
public class Program
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
