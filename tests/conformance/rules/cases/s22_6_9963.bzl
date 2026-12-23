//! case: s22_6_9963
//! doc: spec
//! section: 22.6
//! title: the out modifier selects between two one-parameter constructors at an inline out var
//! rule: Overload resolution considers number, types, the `ref`/`out` modifiers, and
//!   the number of type parameters a method declares of its own
//! cites: 22.4
//! expect: run
//! stdout: 2 10000000000
//! notes: rv-11050 corpus-candidates/ctor_modifier_selects
module Conf;
import System;
import System.Collections.Generic;
public class C public N: int; public constructor(x: int) N := 1; end constructor; public constructor(out x: long) x := 10000000000L; N := 2; end constructor; end C;
public class Program
  public static method Main(): int
    using var g := new C(out var r); Console.WriteLine($"{g.N} {r}");
    return 0;
  end Main;
end Program;
