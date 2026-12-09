//! case: s7_5_7454
//! doc: spec
//! section: 7.5
//! title: the result of ?.ToString("F2") over an IFormattable-bound T? is interpolated into a string
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 14.2
//! expect: run
//! output: <1.50>
//!   <n>
//! issue: 10033
//! notes: harvested from the rev-m39-ff1 review (nc_tostring_fmt_tparam_interp)
module Conf;
public class Program
  static method Q<T>(e: T?): string where T: IFormattable
    var s := e?.ToString("F2") ?? "n";
    return $"<{s}>";
  end Q;
  public static method Main(): int
    var nothing: double? := null;
    var a := Q<double>(1.5);
    var b := Q<double>(nothing);
    Console.WriteLine(a);
    Console.WriteLine(b);
    return 0;
  end Main;
end Program;
