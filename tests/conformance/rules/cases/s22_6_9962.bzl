//! case: s22_6_9962
//! doc: spec
//! section: 22.6
//! title: a pre-declared typed local selects between two constructors that differ in the out type
//! rule: Overloads that differ in the out parameter's type remain legal; when the
//!   inline form's inference is ambiguous between them, disambiguate by
//!   pre-declaring a typed local and passing plain `out x`.
//! cites: 22.4
//! expect: run
//! stdout: 1
//! notes: rv-11050 corpus-candidates/ctor_ambiguous_predeclared (accepting twin)
module Conf;
import System;
import System.Collections.Generic;
public class C public constructor(out x: int) x := 1; end constructor; public constructor(out x: string) x := "a"; end constructor; end C;
public class Program
  public static method Main(): int
    var r: int; using var g := new C(out r); Console.WriteLine(r);
    return 0;
  end Main;
end Program;
