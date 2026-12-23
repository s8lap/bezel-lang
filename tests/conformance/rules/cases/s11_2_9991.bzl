//! case: s11_2_9991
//! doc: spec
//! section: 11.2
//! title: an interface generic ref method is bound to the ref overload, not the by-value one
//! rule: the same parameter modifiers (`ref`, `out`, `owned`, `scoped`), parameter
//!   types that are exactly equal under the interface's substitution
//! cites: 22.6
//! expect: run
//! stdout: 2 1
//! issue: 11092
//! notes: rv-10932 probes/s11_mixed_impl_ref_iface
module Conf;
import System;
import System.Collections;
import System.Collections.Generic;
public interface I
  method Swap<X>(ref a: X, ref b: X);
end I;
public class A: I
  public method Swap<X>(a: X, b: X) Console.WriteLine("plain"); end Swap;
  public method Swap<X>(ref a: X, ref b: X) var t := a; a := b; b := t; end Swap;
end A;
public class Program
  public static method Main(): int
    using var s := new A(); var i: I := s; var a := 1; var b := 2; i.Swap<int>(ref a, ref b); Console.WriteLine($"{a} {b}");
    return 0;
  end Main;
end Program;
