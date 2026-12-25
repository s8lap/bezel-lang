//! case: s37_8_6604
//! doc: spec
//! section: 37.8
//! title: an indexer's setter stores the array the caller gave it, strings and all
//! rule: Whatever the mechanism, a runtime-managed value is not
//!   reclaimed while any live location refers to it — a local in
//!   scope, a parameter of a running activation, a field of an
//!   instance not yet disposed, a slot of a collection of either
//!   family or of an inline array whose holder has not released
//!   it, a capture, a frame-resident binding, a temporary before
//!   its [K8](#sec-kernel-k8) boundary, or a static — whatever
//!   that location's declared type.
//! cites: 37.8, 23.4
//! expect: run
//! stdout: a1
module Conf;
// trace: The indexer's setter stores the caller's array into the holder's field; the read back gives that array, whose slot 0 holds "a1".

public class Holder
  private _v: [2]string := ["p", "q"];
  public property [i: int]: [2]string
    get => _v;
    set => _v := value;
  end;
end Holder;

public class Program
  public static method Mk(k: int): [2]string
    return [$"a{k}", $"b{k}"];
  end Mk;
  public static method Main()
    var h := new Holder();
    h[0] := Mk(1);
    Console.WriteLine(h[0][0]);
  end Main;
end Program;
