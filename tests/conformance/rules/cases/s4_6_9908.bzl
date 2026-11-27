//! case: s4_6_9908
//! doc: spec
//! section: 4.6
//! title: a generic record stored into a field outlives the string local it was built from
//! rule: `string` is **runtime-managed**: its memory is reclaimed automatically.
//! cites: 4.6, 28.9
//! expect: run
//! stdout: 204
//! notes: Harvested from the #9608 review (r43-rev-m250-9608, probe q06_store_field
//!   (over-release guard)). A generic record holding a runtime string (`string` is runtime-managed,
//!   spec 4.6): the single reference is released exactly once, never while a record still names it.
//!   Printed total and no crash only. Keep returns 1 per call (200), and Len reads the last stored
//!   record's string "v199" (4): 204.
module Conf;

public record Box<T>(V: T, K: int);
public class Holder
  private _kept: Box<string>;
  public constructor()
    _kept := new Box<string>("k", 0);
  end constructor;
  public method Keep(o: Box<string>): int
    _kept := o;
    return 1;
  end Keep;
  public method Len(): int
    return _kept.V.Length;
  end Len;
end Holder;

public class Program
  public static method Main()
    var h := new Holder();
    var i := 0;
    var t := 0;
    while i < 200 do
      var s := "v" + i.ToString();
      var b := new Box<string>(s, i);
      t := t + h.Keep(b);
      i := i + 1;
    end;
    Console.WriteLine(t + h.Len());
  end Main;
end Program;
