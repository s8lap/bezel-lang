//! case: l2_18_8451
//! doc: stdlib
//! section: 2.18
//! title: ToString through an IFormattable-bound T? and T renders a DateOnly in every position
//! rule: `DateTime`, `DateOnly`, `TimeOnly` | pattern strings of `yyyy` `MM` `dd` `HH` `mm` `ss` `fff` plus literal separators | e.g. `yyyy-MM-dd HH:mm:ss`; no-format `ToString()` is ISO 8601
//! cites: 2.5, 2.18
//! expect: run
//! output: 2020-01-02
//!   2020-01-02
//!   2020-01-02n
//!   2020-01-02n
//!   2020-01-02
//!   x
//! issue: 10492
//! notes: Harvested from the rev-tostring review. Checks stdout only, since the corpus runner has no leak oracle. Spec 7.5 (`?.` performs the access on a non-null receiver) and 14.2 (a bound admits the intrinsically formattable temporal types) govern the call shapes.
module Conf;
// trace: DateOnly(2020,1,2): no-format ToString() is the date form yyyy-MM-dd (stdlib 2.5) so D0 = 2020-01-02; format yyyy-MM-dd gives the same; N0 on a non-null prints the value then on null the ?? arm prints n, so 2020-01-02n; NF the same with the format; Stored the formatted value; Discarded returns x.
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
    var nothing: DateOnly? := null;
    Console.WriteLine(D0<DateOnly>(new DateOnly(2020, 1, 2)));
    Console.WriteLine(DF<DateOnly>(new DateOnly(2020, 1, 2)));
    Console.WriteLine(N0<DateOnly>(new DateOnly(2020, 1, 2)) + N0<DateOnly>(nothing));
    Console.WriteLine(NF<DateOnly>(new DateOnly(2020, 1, 2)) + NF<DateOnly>(nothing));
    Console.WriteLine(Stored<DateOnly>(new DateOnly(2020, 1, 2)));
    Console.WriteLine(Discarded<DateOnly>(new DateOnly(2020, 1, 2)));
    return 0;
  end Main;
end Program;
