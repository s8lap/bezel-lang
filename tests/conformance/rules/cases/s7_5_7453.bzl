//! case: s7_5_7453
//! doc: spec
//! section: 7.5
//! title: a ?. chain over an IFormattable-bound T? continues on the formatted string or is skipped
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 14.2
//! expect: run
//! output: 3
//!   -1
//! issue: 10033
//! notes: the length of the string "007" is 3; a null receiver skips the whole chain so ?? supplies -1. Harvested from the rev-m39-ff1 review (nc_tostring_fmt_tparam_len_chain)
module Conf;
public class Program
  static method Str(i: int): string
    return $"{i}";
  end Str;
  static method Q<T>(e: T?): string where T: IFormattable
    var n := e?.ToString("D3")?.Length ?? -1;
    return Str(n);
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
