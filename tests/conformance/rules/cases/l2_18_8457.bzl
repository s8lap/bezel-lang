//! case: l2_18_8457
//! doc: stdlib
//! section: 2.18
//! title: e?.ToString("D3") over an IFormattable-bound T? as a call argument renders 007 at int and n for null
//! rule: `D`/`Dn` decimal (n = min digits, zero-padded)
//! cites: 2.18
//! expect: run
//! output: 007
//!   n
//! issue: 10493
//! notes: Harvested from the r45-c-tostring-tparam candidates. The null-conditional call-argument position is the shape #10493 reports. Spec 7.5 (`x?.M` returns null if `x` is null, otherwise performs the access) fixes the null row.
module Conf;
// trace: Q<int>(7): e is non-null so e?.ToString(D3) performs the call and yields 007 (the ?? arm is not taken); Q<int>(nothing): e is null so the chain is null and ?? yields n.
public class Program
  static method Id(s: string): string
    return s;
  end Id;
  static method Q<T>(e: T?): string where T: IFormattable
    return Id(e?.ToString("D3") ?? "n");
  end Q;
  public static method Main(): int
    var nothing: int? := null;
    Console.WriteLine(Q<int>(7));
    Console.WriteLine(Q<int>(nothing));
    return 0;
  end Main;
end Program;
