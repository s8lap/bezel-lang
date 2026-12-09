//! case: l2_18_8454
//! doc: stdlib
//! section: 2.18
//! title: ToString through an IFormattable-bound T? and T renders a TimeSpan in every position
//! rule: `c` (constant: `[-][d.]HH:mm:ss[.fffffff]`) | no-format = `c`
//! cites: 2.5, 2.18
//! expect: run
//! output: 00:00:03
//!   00:00:03
//!   00:00:03n
//!   00:00:03n
//!   00:00:03
//!   x
//! issue: 10492
//! notes: Harvested from the rev-tostring review. Checks stdout only, since the corpus runner has no leak oracle. Same program shape as the DateOnly, TimeOnly, DateTime and Guid rows of this batch.
module Conf;
// trace: TimeSpan.FromSeconds(3) is 3 whole seconds: the constant form is HH:mm:ss with no day part and no fraction (stdlib 2.18 The TimeSpan constant form) so 00:00:03; no-format equals c; null arm adds n; discard returns x.
public class Program
  static method Id(s: string): string
    return s;
  end Id;
  static method D0<T>(e: T): string where T: IFormattable
    return Id(e.ToString());
  end D0;
  static method DF<T>(e: T): string where T: IFormattable
    return Id(e.ToString("c"));
  end DF;
  static method N0<T>(e: T?): string where T: IFormattable
    return Id(e?.ToString() ?? "n");
  end N0;
  static method NF<T>(e: T?): string where T: IFormattable
    return Id(e?.ToString("c") ?? "n");
  end NF;
  static method Stored<T>(e: T): string where T: IFormattable
    var s := e.ToString("c");
    return s;
  end Stored;
  static method Discarded<T>(e: T): string where T: IFormattable
    _ := e.ToString("c");
    return "x";
  end Discarded;
  public static method Main(): int
    var nothing: TimeSpan? := null;
    Console.WriteLine(D0<TimeSpan>(TimeSpan.FromSeconds(3)));
    Console.WriteLine(DF<TimeSpan>(TimeSpan.FromSeconds(3)));
    Console.WriteLine(N0<TimeSpan>(TimeSpan.FromSeconds(3)) + N0<TimeSpan>(nothing));
    Console.WriteLine(NF<TimeSpan>(TimeSpan.FromSeconds(3)) + NF<TimeSpan>(nothing));
    Console.WriteLine(Stored<TimeSpan>(TimeSpan.FromSeconds(3)));
    Console.WriteLine(Discarded<TimeSpan>(TimeSpan.FromSeconds(3)));
    return 0;
  end Main;
end Program;
