//! case: s5_1_6422
//! doc: spec
//! section: 5.1
//! title: a null-conditional read of a component does not fit an Object parameter
//! rule: A nullable `T?` is none of these kinds: by the lifting rule above it
//!   converts at most to `Object?`, never to `Object` (§7.1), so an
//!   un-narrowed `Animal?` is rejected at an `Object` parameter as it is at
//!   an `Animal` one
//! cites: 5.1, 7.5
//! expect: reject
//! diagnostic: nullable
//! notes: Harvested from the rev-m63 (rvm-11361-pre) review's harvest list,
//!   program h01. §7.5 types the null-conditional read of a component as
//!   int?, so the argument at the Object parameter of Console.WriteLine is a
//!   nullable value type; §5.1 gives it a conversion at most to Object?, never
//!   to Object, so the call is a compile error.
module Conf;

import System;
import System.Serialization;

public class Program
  public static method Main()
    var o := new JsonOptions(false, 2, false, false, 64);
    Console.WriteLine(o?.MaxDepth);
  end Main;
end Program;
