//! case: s7_5_7451
//! doc: spec
//! section: 7.5
//! title: ?.ToString(format) over an IFormattable-bound T? performs the formatted call, or answers null
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 14.2
//! expect: run
//! output: 007
//!   n
//! issue: 10033
//! notes: stdlib 2.18: the integer D/Dn specifier zero-pads to n digits; the null receiver skips the call so ?? supplies n. Harvested from the rev-m39-ff1 review (nc_tostring_fmt_tparam_int_d3)
module Conf;
public class Program
  static method Q<T>(e: T?): string where T: IFormattable
    return e?.ToString("D3") ?? "n";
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
