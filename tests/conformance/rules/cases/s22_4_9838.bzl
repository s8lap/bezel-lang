//! case: s22_4_9838
//! doc: spec
//! section: 22.4
//! title: an inline out var of a generic class constructor takes the closed type argument
//! rule: `out var name` declares a new variable inline. Its type is inferred from the
//!   method's `out` parameter declaration
//! cites: 14.1
//! expect: run
//! stdout: 10000000000
//! notes: rv-11050 corpus-candidates/ctor_generic_out_long
module Conf;
import System;
import System.Collections.Generic;
public class C<T> public constructor(v: T, out x: T) x := v; end constructor; end C;
public class Program
  public static method Main(): int
    using var g := new C<long>(10000000000L, out var r); Console.WriteLine(r);
    return 0;
  end Main;
end Program;
