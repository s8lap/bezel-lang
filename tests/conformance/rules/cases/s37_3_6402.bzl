//! case: s37_3_6402
//! doc: spec
//! section: 37.3
//! title: a slot of an owning inline array in an owned local may be disposed
//! rule: ... requires a receiver the disposer owns ... an owned local or `owned` parameter, a `using var`, an unbound owned temporary (§37.6), a `move` result, or an `owned` field — or a slot of an owning inline array (§15.1.1) a field holds — read by code of the owning object's declaring type, or a slot of an owning inline array held by an owned local or `owned` parameter of the body ...
//! cites: 37.3, 15.1.1
//! expect: run
//! stdout: drop
//! notes: r49-m78-11325 corpus-candidates/local_owning_inline_array_slot_11325.bzl.
//!   The slot of the owning inline array is held by an owned local of the
//!   body, which is one of the receivers §37.3 admits; the element's
//!   destructor prints "drop", which is the first line of standard output.

module Conf;
import System;
public class I
  public N: int := 7;
  destructor
    Console.WriteLine("drop");
  end destructor;
end I;
public class Program
  public static method Main(): int
    using var a: [2 owned]I := [new I(), new I()];
    a[0].Dispose();
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
