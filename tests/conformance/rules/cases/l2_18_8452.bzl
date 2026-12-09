//! case: l2_18_8452
//! doc: stdlib
//! section: 2.18
//! title: ToString through an IFormattable-bound T? and T renders a TimeOnly in every position
//! rule: `DateTime`, `DateOnly`, `TimeOnly` | pattern strings of `yyyy` `MM` `dd` `HH` `mm` `ss` `fff` plus literal separators | e.g. `yyyy-MM-dd HH:mm:ss`; no-format `ToString()` is ISO 8601
//! cites: 2.5, 2.18
//! expect: run
//! output: 01:02:03
//!   01:02:03
//!   01:02:03n
//!   01:02:03n
//!   01:02:03
//!   x
//! issue: 10492
//! notes: Harvested from the rev-tostring review. Checks stdout only, since the corpus runner has no leak oracle. Same program shape as the DateOnly, DateTime, TimeSpan and Guid rows of this batch.
module Conf;
// trace: TimeOnly(1,2,3): no-format ToString() is HH:mm:ss (stdlib 2.5) so 01:02:03; format HH:mm:ss gives the same two-digit zero-padded fields (stdlib 2.18 Temporal field widths); null arm adds n; discard returns x.
public class Program
  static method Id(s: string): string
    return s;
  end Id;
  static method D0<T>(e: T): string where T: IFormattable
    return Id(e.ToString());
  end D0;
  static method DF<T>(e: T): string where T: IFormattable
    return Id(e.ToString("HH:mm:ss"));
  end DF;
  static method N0<T>(e: T?): string where T: IFormattable
    return Id(e?.ToString() ?? "n");
  end N0;
  static method NF<T>(e: T?): string where T: IFormattable
    return Id(e?.ToString("HH:mm:ss") ?? "n");
  end NF;
  static method Stored<T>(e: T): string where T: IFormattable
    var s := e.ToString("HH:mm:ss");
    return s;
  end Stored;
  static method Discarded<T>(e: T): string where T: IFormattable
    _ := e.ToString("HH:mm:ss");
    return "x";
  end Discarded;
  public static method Main(): int
    var nothing: TimeOnly? := null;
    Console.WriteLine(D0<TimeOnly>(new TimeOnly(1, 2, 3)));
    Console.WriteLine(DF<TimeOnly>(new TimeOnly(1, 2, 3)));
    Console.WriteLine(N0<TimeOnly>(new TimeOnly(1, 2, 3)) + N0<TimeOnly>(nothing));
    Console.WriteLine(NF<TimeOnly>(new TimeOnly(1, 2, 3)) + NF<TimeOnly>(nothing));
    Console.WriteLine(Stored<TimeOnly>(new TimeOnly(1, 2, 3)));
    Console.WriteLine(Discarded<TimeOnly>(new TimeOnly(1, 2, 3)));
    return 0;
  end Main;
end Program;
