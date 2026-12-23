//! case: s22_6_9961
//! doc: spec
//! section: 22.6
//! title: two constructors differing only in an out parameter type make an inline out var ambiguous
//! rule: Overloads that differ in the out parameter's type remain legal; when the
//!   inline form's inference is ambiguous between them, disambiguate by
//!   pre-declaring a typed local and passing plain `out x`.
//! cites: 22.4
//! expect: reject
//! diagnostic: ambiguous
//! notes: rv-11050 corpus-candidates/ctor_ambiguous_out_type
module Conf;
import System;
import System.Collections.Generic;
public class C public constructor(out x: int) x := 1; end constructor; public constructor(out x: string) x := "a"; end constructor; end C;
public class Program
  public static method Main(): int
    using var g := new C(out var r); Console.WriteLine("no");
    return 0;
  end Main;
end Program;
