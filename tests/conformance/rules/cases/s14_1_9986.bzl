//! case: s14_1_9986
//! doc: spec
//! section: 14.1
//! title: a base constructor that throws after recursion is reached through clause and base() chains
//! rule: An instantiation of a generic declaration is the constructed type or
//!   constructed member obtained by substituting type arguments for its type
//!   parameters
//! cites: 14.1, 12.8
//! expect: run
//! output: 20
//! issue: 3524
//! notes: Trace: every construction throws at k=0; two per turn, ten turns. Base fails with "Call parameter type does not match function signature" in the LLVM verifier.
module Conf;
import System;
public class B<T>
  public it: T; public owned next: B<T>?; public depth: int;
  public constructor(v: T, k: int) it := v; depth := k; if k > 0 then next := new B<T>(v, k - 1); else throw new Exception("deep"); end if; end constructor;
end B;
public class D(v: string): B<string>(v, 3) end D;
public class H: B<string>
  public constructor(v: string) base(v, 2); end constructor;
end H;
public class Program
  public static method Main(): int
    var n := 0;
    for var i in 0..<10 do
      try using var a := new D("x"); catch Exception => do n += 1; end end try;
      try using var a := new H("x"); catch Exception => do n += 1; end end try;
    end for;
    Console.WriteLine(n);
    return 0;
  end Main;
end Program;
