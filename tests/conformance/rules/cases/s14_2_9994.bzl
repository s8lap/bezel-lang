//! case: s14_2_9994
//! doc: spec
//! section: 14.2
//! title: a swapped generic bound's members resolve at the bound's own arguments (accepted)
//! rule: Inside the generic body, T's surface includes IFoo's members, regardless of which conformance category T belongs to
//! cites: 14.2, 5.1
//! expect: run
//! output: 5
//! issue: 10097
//! notes: Harvested from rev-c51 (c1). Twin: s14_2_9995 (the reject).
module Conf;
// trace: E: IP<B,A>, so GetA() has the interface's A replaced by the caller's B, and GetB() yields the caller's A; both declarations are well-typed, Map<int>(5) returns 5.
public interface IP<A, B>
  method GetA(): A;
  method GetB(): B;
  method Map<V>(v: V): V;
end IP;
public class Impl: IP<string, int>
  public constructor() end constructor;
  public method GetA(): string return "hi"; end GetA;
  public method GetB(): int return 7; end GetB;
  public method Map<V>(v: V): V return v; end Map;
end Impl;
public class Prog
  static method D<A, B, E>(e: E): int where E: IP<B, A>
    var x: B := e.GetA();
    var y: A := e.GetB();
    var z: int := e.Map<int>(5);
    return z;
  end D;
  public static method Main()
    using var a := new Impl();
    Console.WriteLine(D<int, string, Impl>(a));
  end Main;
end Prog;
