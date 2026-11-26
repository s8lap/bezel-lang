//! case: s27_6_9942
//! doc: spec
//! section: 27.6
//! title: a bound method reference over a generic choice receiver copies it at formation
//! rule: the instance is captured at formation — by reference for class- or interface-typed receivers, by copy for value-shaped receivers — a record, an enum, a copyable choice,
//! cites: 27.6, 35.2
//! expect: run
//! output: 400
//! notes: Harvested from the #9363 review (r43-rev-m168-9363, p05_generic_str). Res<string> and Res<int> are
//!   copyable choices. MkS forms `v.IsOk` over Ok("helloworld") and then reassigns `v := Res<string>.Bad`;
//!   the copy still answers True, so each of the 200 iterations adds 1. The Holder<int> arm stores
//!   `r.IsOk` over Ok(i) from a by-value parameter and reads it later, adding 1 more: 400. A capture by
//!   reference to `v` would answer False after the reassignment and total 200.
module Conf;

public choice Res<T> Ok(v: T), Bad;
  public method IsOk(): bool => (case this of Ok(var x) => true, Bad => false);
end Res;

public class Holder<T>
  public f: (() -> bool)? := null;
  public method Put(r: Res<T>)
    f := r.IsOk;
  end Put;
end Holder;

public class Program
  private static method MkS(): () -> bool
    var v: Res<string> := Res<string>.Ok("hello" + "world");
    var f: () -> bool := v.IsOk;
    v := Res<string>.Bad;
    return f;
  end MkS;

  public static method Main()
    var i := 0;
    var n := 0;
    while i < 200 do
      if MkS()() then n := n + 1; end;
      using var h := new Holder<int>();
      h.Put(Res<int>.Ok(i));
      if h.f!() then n := n + 1; end;
      i := i + 1;
    end;
    Console.WriteLine(n);
  end Main;
end Program;
