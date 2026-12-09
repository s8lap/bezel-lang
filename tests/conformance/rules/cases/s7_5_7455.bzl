//! case: s7_5_7455
//! doc: spec
//! section: 7.5
//! title: the result of ?.ToString() over an IFormattable-bound T? is stored into a string? field
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 14.2
//! expect: run
//! output: 7
//!   n
//! issue: 10033
//! notes: harvested from the rev-m39-ff1 review (nc_tostring_0_tparam_field_store)
module Conf;
public class Holder
  public v: string? := null;
  public constructor()
  end constructor;
end Holder;
public class Program
  static method Q<T>(e: T?): string where T: IFormattable
    using var h := new Holder();
    h.v := e?.ToString();
    return h.v ?? "n";
  end Q;
  public static method Main(): int
    var nothing: int? := null;
    var a := Q<int>(7);
    var b := Q<int>(nothing);
    Console.WriteLine(a);
    Console.WriteLine(b);
    return 0;
  end Main;
end Program;
