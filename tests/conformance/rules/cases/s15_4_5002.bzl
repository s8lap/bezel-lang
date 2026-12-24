//! case: s15_4_5002
//! doc: spec
//! section: 15.4
//! title: an unsuffixed literal beyond int's range takes the set element's declared type
//! rule: For `Set<T>`, the literal elements must have type `T`. … An
//!   unsuffixed integer literal … whose value exceeds `int`'s range … is
//!   admitted exactly where §5.1's constant narrowing admits one — at a
//!   declared integer target whose range contains it, taking that target's
//!   type, … and the two component-typed sites beside the family that §5.1
//!   names, a collection-literal element and an enum constant value (§10.2) …
//! cites: 15.4, 4.2, 5.1
//! expect: run
//! stdout: 1
//! notes: r49-m37-10940 corpus-candidates/c15_set_ok.bzl, with the element
//!   written as the unsuffixed literal that exceeds int's range.
module Conf;
import System;
public class Program
  public static method Main(): int
    var a: Set<long> := [3_000_000_000];
    Console.WriteLine(a.Count);
    return 0;
  end Main;
end Program;
