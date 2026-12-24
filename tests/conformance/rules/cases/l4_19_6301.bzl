//! case: l4_19_6301
//! doc: stdlib
//! section: 4.19
//! title: a class type argument is refused at FrozenArray's instantiation
//! rule: `T` is restricted by the compiler to sendable value types and `string` (a compiler-intrinsic restriction in the `Atomic<T>` style, checked at instantiation per language spec §3.6) ...
//! cites: 4.19
//! expect: reject
//! diagnostic: requires a sendable value type or string
//! notes: rvm-10921 probes/q01_frozen_class.bzl.
//!   A class is not a sendable value type, so the instantiation is refused at the `FrozenArray<Dog>` type argument; the message names the type argument as §4.19 requires ("In the message, `T` stands for the type argument at the instantiation").

module Conf;
import System;
import System.Collections;
public class Dog
end Dog;
public class Program
  public static method Main(): int
    var a: Array<Dog> := [new Dog()];
    using var z := FrozenArray<Dog>.From(a);
    Console.WriteLine(z.Length);
    return 0;
  end Main;
end Program;
