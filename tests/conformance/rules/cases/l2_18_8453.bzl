//! case: l2_18_8453
//! doc: stdlib
//! section: 2.18
//! title: ToString through an IFormattable-bound T? and T renders a DateTime in every position
//! rule: `DateTime`, `DateOnly`, `TimeOnly` | pattern strings of `yyyy` `MM` `dd` `HH` `mm` `ss` `fff` plus literal separators | e.g. `yyyy-MM-dd HH:mm:ss`; no-format `ToString()` is ISO 8601
//! cites: 2.5, 2.18
//! expect: run
//! output: 2020-01-02T00:00:00
//!   2020-01-02
//!   2020-01-02T00:00:00n
//!   2020-01-02n
//!   2020-01-02
//!   x
//! issue: 10492
//! notes: Harvested from the rev-tostring review. Checks stdout only, since the corpus runner has no leak oracle. Same program shape as the DateOnly, TimeOnly, TimeSpan and Guid rows of this batch.
module Conf;
// trace: DateTime(2020,1,2) has time 00:00:00: no-format ToString() is yyyy-MM-ddTHH:mm:ss (stdlib 2.5) so 2020-01-02T00:00:00; format yyyy-MM-dd gives 2020-01-02; c-line = no-format + n, d-line = format + n; discard returns x.
public class Program
  static method Id(s: string): string
    return s;
  end Id;
  static method D0<T>(e: T): string where T: IFormattable
    return Id(e.ToString());
  end D0;
  static method DF<T>(e: T): string where T: IFormattable
    return Id(e.ToString("yyyy-MM-dd"));
  end DF;
  static method N0<T>(e: T?): string where T: IFormattable
    return Id(e?.ToString() ?? "n");
  end N0;
  static method NF<T>(e: T?): string where T: IFormattable
    return Id(e?.ToString("yyyy-MM-dd") ?? "n");
  end NF;
  static method Stored<T>(e: T): string where T: IFormattable
    var s := e.ToString("yyyy-MM-dd");
    return s;
  end Stored;
  static method Discarded<T>(e: T): string where T: IFormattable
    _ := e.ToString("yyyy-MM-dd");
    return "x";
  end Discarded;
  public static method Main(): int
    var nothing: DateTime? := null;
    Console.WriteLine(D0<DateTime>(new DateTime(2020, 1, 2)));
    Console.WriteLine(DF<DateTime>(new DateTime(2020, 1, 2)));
    Console.WriteLine(N0<DateTime>(new DateTime(2020, 1, 2)) + N0<DateTime>(nothing));
    Console.WriteLine(NF<DateTime>(new DateTime(2020, 1, 2)) + NF<DateTime>(nothing));
    Console.WriteLine(Stored<DateTime>(new DateTime(2020, 1, 2)));
    Console.WriteLine(Discarded<DateTime>(new DateTime(2020, 1, 2)));
    return 0;
  end Main;
end Program;
