//! case: s37_3_6403
//! doc: spec
//! section: 37.3
//! title: a slot of an owning inline array a field holds is disposed by its declaring type
//! rule: ... requires a receiver the disposer owns ... an owned local or `owned` parameter, a `using var`, an unbound owned temporary (§37.6), a `move` result, or an `owned` field — or a slot of an owning inline array (§15.1.1) a field holds — read by code of the owning object's declaring type, or a slot of an owning inline array held by an owned local or `owned` parameter of the body ...
//! cites: 37.3, 13.1, 15.1.1
//! expect: run
//! stdout: drop
//! notes: r49-m78-11325 corpus-candidates/declaring_type_own_slot_11325.bzl.
//!   The slot is held by a field of class O and the read is in code of O,
//!   the owning object's declaring type, which §37.3 admits; the element's
//!   destructor prints "drop", which is the first line of standard output.

module Conf;
import System;
public class I
  public N: int := 7;
  destructor
    Console.WriteLine("drop");
  end destructor;
end I;
public class O
  public S: [2 owned]I := [new I(), new I()];
  public method Close(): int
    this.S[0].Dispose();
    return 0;
  end Close;
end O;
public class Program
  public static method Main(): int
    using var o := new O();
    o.Close();
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
