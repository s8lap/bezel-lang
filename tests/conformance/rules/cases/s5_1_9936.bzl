//! case: s5_1_9936
//! doc: spec
//! section: 5.1
//! title: an Encoding does not implicitly convert to an int local
//! rule: A value of one type implicitly converts to another when no programmer-visible information is
//!   lost
//! cites: 5.1
//! expect: reject
//! diagnostic: implicitly
//! issue: 10024
//! notes: Harvested from the #10024 review (rev-c20, probe b_builtin_type_reject_encoding; written
//!   fresh from 5.1). Encoding is a standard-library class (stdlib 3.2). 5.1's tables list
//!   primitive-to-primitive rows only, and its reference conversions are identity, base class up to
//!   Object, Object, implemented interfaces, extended interfaces and variance: none leads from a
//!   class to int, so `var n: int := x` is rejected. Before the fix the compiler accepted it for the
//!   standard-library class names. Admitting twin: s5_1_9941.
module Conf;
// trace: x is an Encoding, a class; the declaration needs Encoding -> int, which no row of 5.1 gives,
// trace: so the local's initializer is rejected at that line

public class Program
  public static method F(x: Encoding): int
    var n: int := x;
    return n;
  end F;

  public static method Main()
    Console.WriteLine(F(Encoding.UTF8));
  end Main;
end Program;
