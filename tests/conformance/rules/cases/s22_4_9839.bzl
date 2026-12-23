//! case: s22_4_9839
//! doc: spec
//! section: 22.4
//! title: constructor overload selection by the first argument types the inline out var
//! rule: `out var name` declares a new variable inline. Its type is inferred from the
//!   method's `out` parameter declaration
//! cites: 22.6
//! expect: run
//! stdout: s7
//! notes: rv-11050 corpus-candidates/ctor_overload_types_recipient
module Conf;
import System;
import System.Collections.Generic;
public class C public constructor(v: long, out x: long) x := v; end constructor; public constructor(v: string, out x: string) x := v; end constructor; end C;
public class Program
  public static method Main(): int
    using var g := new C($"s{7}", out var r); Console.WriteLine(r);
    return 0;
  end Main;
end Program;
