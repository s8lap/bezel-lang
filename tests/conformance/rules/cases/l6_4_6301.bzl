//! case: l6_4_6301
//! doc: stdlib
//! section: 6.4
//! title: a floating-point type argument is refused at AtomicInteger's instantiation
//! rule: `T` is restricted by the compiler to the primitive integer types: `byte`, `sbyte`, `short`, `ushort`, `int`, `uint`, `long`, `ulong`.
//! cites: 6.4
//! expect: reject
//! diagnostic: requires a primitive integer type
//! notes: rvm-10921 probes/q07_atomic_integer_double.bzl.
//!   `double` is outside the primitive integer types, so the instantiation is refused at the `AtomicInteger<double>` type argument.

module Conf;
import System;
import System.Threading;
public class Program
  public static method Main(): int
    using var a := new AtomicInteger<double>(1.0);
    Console.WriteLine(a.Value);
    return 0;
  end Main;
end Program;
