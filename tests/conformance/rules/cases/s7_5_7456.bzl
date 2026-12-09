//! case: s7_5_7456
//! doc: spec
//! section: 7.5
//! title: ?.ToString() over an IFormattable-bound record T? dispatches the record's own override
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 14.2, 8.5
//! expect: run
//! output: Pt
//!   n
//! issue: 10033
//! notes: spec 8.5: ToString is invoked via virtual dispatch, so the record's override is the member the access reaches; only the ?. spelling is asserted here (the . spelling is a separate open issue). Harvested from the rev-m39-ff1 review (nc_tostring_0_tparam_record_override)
module Conf;
public record Pt(X: int): IFormattable
  public method ToString(format: string): string
    return "Pt " + format;
  end ToString;
  public override method ToString(): string
    return "Pt";
  end ToString;
end Pt;
public class Program
  static method Q<T>(e: T?): string where T: IFormattable
    return e?.ToString() ?? "n";
  end Q;
  public static method Main(): int
    var nothing: Pt? := null;
    var a := Q<Pt>(new Pt(3));
    var b := Q<Pt>(nothing);
    Console.WriteLine(a);
    Console.WriteLine(b);
    return 0;
  end Main;
end Program;
