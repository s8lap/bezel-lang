//! case: s5_1_5004
//! doc: spec
//! section: 5.1
//! title: an integer element is not implicitly convertible to an enum element type
//! rule: The following are never implicit: … Between an enum and its
//!   underlying integer.
//! cites: 5.1, 15.4, 10.2
//! expect: reject
//! diagnostic: never implicit
//! notes: r49-m37-10940 corpus-candidates/b23_enum_element_bare_literal.bzl,
//!   with the literal reduced to a value that fits int so that the single
//!   error ground is the enum/underlying conversion at the element.
module Conf;
import System;
public enum E: long
  A := 3_000_000_000;
end E;
public class Program
  public static method Main(): int
    var a: Array<E> := [3];
    Console.WriteLine(a[0]);
    return 0;
  end Main;
end Program;
