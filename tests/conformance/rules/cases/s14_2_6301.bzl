//! case: s14_2_6301
//! doc: spec
//! section: 14.2
//! title: the function the bound's member returns is called in the generic body
//! rule: Inside the generic body, T's surface includes IFoo's members, regardless of which conformance category T belongs to; the body cannot tell whether T was satisfied by a class, a record, an enum, an interface, a primitive, or another type parameter, and does not need to.
//! cites: 14.2, 5.1
//! expect: run
//! stdout: 7
//! notes: r49-11309-final corpus-candidates/call_of_function_result.bzl.
//!   Inside the generic body the type parameter's surface includes the bound interface's members, so `e.Get(1)` resolves and the function value it returns is called; `5 + 2` is 7, so the first line is "7".

module Conf;
import System;
import System.Collections.Generic;
import System.Threading.Tasks;
public interface IA
  method Get(v: int): (int) -> int;
end IA;
public class CA: IA
  public method Get(v: int): (int) -> int => lambda(q: int) => q + 2;
end CA;
public class P
  public static method S<E>(e: E): int where E: IA => e.Get(1)(5);
end P;
public class Program
  public static method Main(): int
    using var c := new CA();
    Console.WriteLine(P.S(c));
    return 0;
  end Main;
end Program;
