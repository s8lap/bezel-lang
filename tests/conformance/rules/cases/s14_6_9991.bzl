//! case: s14_6_9991
//! doc: spec
//! section: 14.6
//! title: a recursive generic field may name the closed type IEnumerable<int>
//! rule: every edge must substitute each type parameter of its target with either a
//!   bare type parameter in scope at the source declaration — the source's own,
//!   or an enclosing declaration's — or a closed type (a type containing no type
//!   parameter)
//! cites: 14.1
//! expect: run
//! stdout: ok
//! issue: 11067
//! notes: rv-minimax-B corpus-candidates/g09_enumint
module Conf;
import System;
public sealed class P<T>
  public owned Next: P<IEnumerable<int>>? := null;
end P;

public class Program
  public static method Main(): int
    using var a := new P<int>();
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
