//! case: l4_19_6303
//! doc: stdlib
//! section: 4.19
//! title: a string type argument is admitted at FrozenArray's instantiation
//! rule: `T` is restricted by the compiler to sendable value types and `string` (a compiler-intrinsic restriction in the `Atomic<T>` style, checked at instantiation per language spec §3.6) ...
//! cites: 4.19
//! expect: run
//! stdout: 1
//! notes: r49-m80-10921 corpus-candidates/a10922_admit_frozen_string.bzl.
//!   `string` is one of the two admitted type arguments, so the instantiation is admitted; the frozen array holds one element, so the first line is "1".

module Conf;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var xs: Array<string> := ["a"];
    using var z := FrozenArray<string>.From(xs);
    Console.WriteLine(z.Length);
    return 0;
  end Main;
end Program;
