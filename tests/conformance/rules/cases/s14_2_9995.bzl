//! case: s14_2_9995
//! doc: spec
//! section: 14.2
//! title: a swapped generic bound's member result is not the unswapped type parameter (rejected)
//! rule: Inside the generic body, T's surface includes IFoo's members, regardless of which conformance category T belongs to
//! cites: 14.2, 5.1
//! expect: reject
//! diagnostic: convert
//! issue: 10097
//! notes: Harvested from rev-c51 (c2). Twin: s14_2_9994 (the accepted swap).
module Conf;
// trace: E: IP<B,A>, so e.GetA() has type B (the interface's A at the bound's argument B); initializing a local of the distinct type parameter A from a B has no row in 5.1's conversions, so `var x: A := e.GetA()` is the single error.
public interface IP<A, B>
  method GetA(): A;
end IP;
public class Prog
  static method D<A, B, E>(e: E): int where E: IP<B, A>
    var x: A := e.GetA();
    return 1;
  end D;
  public static method Main()
  end Main;
end Prog;
