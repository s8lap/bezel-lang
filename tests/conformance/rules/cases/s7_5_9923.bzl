//! case: s7_5_9923
//! doc: spec
//! section: 7.5
//! title: `?.IsReadOnly` on an owning-interface view in a 300x loop reports presence consistently
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 7.5, 4.2
//! expect: run
//! stdout: 900
//! issue: 8614
module Conf;

public class R
  public V: int;
  public constructor(v: int)
    V := v;
  end constructor;
end R;

public class Program
  public static method Main()
    var n := 0;
    var i := 0;
    while i < 300 do
      using var a := new OwningArray<R>();
      a.Add(move (new R(1)));
      a.Add(move (new R(2)));
      var c: IOwningList<R>? := a;
      var d: IOwningCollection<R>? := a;
      var z: IOwningList<R>? := null;
      const b: bool? := c?.IsReadOnly;
      if b <> null then n := n + 1; end;
      const e: bool? := d?.IsReadOnly;
      if e <> null then n := n + 1; end;
      const f: bool? := z?.IsReadOnly;
      if f = null then n := n + 1; end;
      i := i + 1;
    end while;
    Console.WriteLine(n);
  end Main;
end Program;
