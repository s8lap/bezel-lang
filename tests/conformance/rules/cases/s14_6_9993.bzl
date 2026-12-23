//! case: s14_6_9993
//! doc: spec
//! section: 14.6
//! title: recursion through closed type arguments builds and runs
//! rule: every edge must substitute each type parameter of its target with either a
//!   bare type parameter in scope at the source declaration — the source's own,
//!   or an enclosing declaration's — or a closed type (a type containing no type
//!   parameter)
//! cites: 14.1
//! expect: run
//! stdout: 200
//! issue: 11067
//! notes: rv-minimax-B corpus-candidates/g28_real_nodes
module Conf;
import System;
public sealed class P<T>
  public owned Next: P<Array<int>>? := null;
  public static method Depth(n: int): int
    if n = 0 then return 0; end if;
    using var q := new P<DateTime>();
    return 1 + P<Array<int>>.Depth(n - 1);
  end Depth;
end P;

public class Program
  public static method Main(): int
    using var a := new P<int>();
    a.Next := new P<Array<int>>();
    Console.WriteLine(P<int>.Depth(200));
    return 0;
  end Main;
end Program;
