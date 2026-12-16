//! case: s7_4_6101
//! doc: spec
//! section: 7.4
//! title: a member access on a null-able decimal that is not narrowed is refused
//! rule: Member access, method calls, and indexing on a nullable value are compile errors unless
//!   the compiler has narrowed it to non-null
//! cites: 7.4
//! expect: reject
//! diagnostic: nullable
//! notes: Reject control for #10683; admitting twin: the narrowed-decimal CompareTo case in stdlib
//!   2.8.
module Conf;
public class Program
  public static method Main()
    var d: decimal? := null;
    var x: decimal := 2.5m;
    Console.WriteLine(d.CompareTo(x));
  end Main;
end Program;
