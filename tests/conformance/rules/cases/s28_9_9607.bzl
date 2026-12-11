//! case: s28_9_9607
//! doc: spec
//! section: 28.9
//! title: a function value read from an Array<Object> slot stays callable after RemoveAt and Clear
//! rule: the type's lifetime is managed by the runtime without user involvement. ... `Clear()`,
//!   `Remove`, and `RemoveAt` remove without disposing
//! cites: 28.9, 28.11
//! expect: run
//! stdout: 11
//! notes: Harvested from rev-m100 (probe array_object_fn_read_survives_removeat). Function values
//!   are runtime-managed (28.9); a collection slot holding one is a shared-reference slot
//!   (28.11).
module Conf;
// trace: RemoveAt(0) and Clear() remove the slots without disposing; o and p hold the runtime-
//   managed closures, f called gives 1 and g gives 10, sum 11. Function-typed values carry no
//   disposal obligation (28.9) and the producing locals' scope end disposes nothing.
import System;
import System.Collections;

public class Program
  public static method Main()
    using var a: Array<Object> := new Array<Object>();
    do
      var f: () -> int := lambda() => 1;
      var g: () -> int := lambda() => 10;
      a.Add(f);
      a.Add(g);
    end;
    var o := a[0];
    a.RemoveAt(0);
    var p := a[0];
    a.Clear();
    Console.WriteLine((o as () -> int)!() + (p as () -> int)!());
  end Main;
end Program;
