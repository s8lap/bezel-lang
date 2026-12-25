//! case: s7_5_6402
//! doc: spec
//! section: 7.5
//! title: a null-conditional read of a component through an array slot is its value
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access. The
//!   result type is always nullable
//! cites: 7.5
//! expect: run
//! output: 64
//! notes: Harvested from the rev-m63 (rvm-11361-pre) review's round-2 harvest
//!   list, program qc_elm_jsonmaxd - the slot-read twin of s7_5_6401. The
//!   slot holds a JsonOptions, which is not nullable, so the null check
//!   cannot fire and the access occurs: the read is MaxDepth's value, lifted
//!   to int? by §7.5's always-nullable result type. JsonOptions declares
//!   MaxDepth: int, and the value written here is 64.
module Conf;

import System;
import System.Serialization;

public class Program
  public static method Main()
    var arr: [1]JsonOptions := [new JsonOptions(true, 2, true, true, 64)];
    var x: int? := arr[0]?.MaxDepth;
    Console.WriteLine(x ?? -1);
  end Main;
end Program;
