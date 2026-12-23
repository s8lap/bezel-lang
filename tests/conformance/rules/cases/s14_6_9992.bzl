//! case: s14_6_9992
//! doc: spec
//! section: 14.6
//! title: a recursive generic field may name a closed array type through an alias
//! rule: every edge must substitute each type parameter of its target with either a
//!   bare type parameter in scope at the source declaration — the source's own,
//!   or an enclosing declaration's — or a closed type (a type containing no type
//!   parameter)
//! cites: 27.8
//! expect: run
//! stdout: ok
//! issue: 11067
//! notes: rv-minimax-B corpus-candidates/g18_arrAliasDT
module Conf;
import System;
type D := DateTime;
public sealed class P<T>
  public owned Next: P<Array<D>>? := null;
end P;

public class Program
  public static method Main(): int
    using var a := new P<int>();
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
