//! case: l2_18_8456
//! doc: stdlib
//! section: 2.18
//! title: e.ToString("D3") over an IFormattable-bound T as a call argument renders 007 at int
//! rule: `D`/`Dn` decimal (n = min digits, zero-padded)
//! cites: 2.18
//! expect: run
//! output: 007
//! issue: 10493
//! notes: Harvested from the r45-c-tostring-tparam candidates. The call-argument position is the shape #10493 reports. Spec 7.5 and 14.2 govern the call shape.
module Conf;
// trace: Q<int>(7): D3 is decimal with at least 3 digits zero-padded (stdlib 2.18 integers row) so 7 renders 007; passed through Id unchanged.
public class Program
  static method Id(s: string): string
    return s;
  end Id;
  static method Q<T>(e: T): string where T: IFormattable
    return Id(e.ToString("D3"));
  end Q;
  public static method Main(): int
    Console.WriteLine(Q<int>(7));
    return 0;
  end Main;
end Program;
