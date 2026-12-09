//! case: l2_18_8455
//! doc: stdlib
//! section: 2.18
//! title: ToString through an IFormattable-bound T? and T renders a Guid in every position
//! rule: `D` (hyphenated, lowercase), `N` (no hyphens) | no-format = `D`
//! cites: 2.6, 2.18
//! expect: run
//! output: 00000000-0000-0000-0000-000000000000
//!   00000000000000000000000000000000
//!   00000000-0000-0000-0000-000000000000n
//!   00000000000000000000000000000000n
//!   00000000000000000000000000000000
//!   x
//! issue: 10492
//! notes: Harvested from the rev-tostring review. Checks stdout only, since the corpus runner has no leak oracle. Guid.Empty is the all-zero UUID (stdlib 2.6).
module Conf;
// trace: Guid.Empty is all-zero (stdlib 2.6): no-format is the D form, hyphenated 8-4-4-4-12 zeros; format N is 32 zeros with no hyphens; null arm adds n; discard returns x.
public class Program
  static method Id(s: string): string
    return s;
  end Id;
  static method D0<T>(e: T): string where T: IFormattable
    return Id(e.ToString());
  end D0;
  static method DF<T>(e: T): string where T: IFormattable
    return Id(e.ToString("N"));
  end DF;
  static method N0<T>(e: T?): string where T: IFormattable
    return Id(e?.ToString() ?? "n");
  end N0;
  static method NF<T>(e: T?): string where T: IFormattable
    return Id(e?.ToString("N") ?? "n");
  end NF;
  static method Stored<T>(e: T): string where T: IFormattable
    var s := e.ToString("N");
    return s;
  end Stored;
  static method Discarded<T>(e: T): string where T: IFormattable
    _ := e.ToString("N");
    return "x";
  end Discarded;
  public static method Main(): int
    var nothing: Guid? := null;
    Console.WriteLine(D0<Guid>(Guid.Empty));
    Console.WriteLine(DF<Guid>(Guid.Empty));
    Console.WriteLine(N0<Guid>(Guid.Empty) + N0<Guid>(nothing));
    Console.WriteLine(NF<Guid>(Guid.Empty) + NF<Guid>(nothing));
    Console.WriteLine(Stored<Guid>(Guid.Empty));
    Console.WriteLine(Discarded<Guid>(Guid.Empty));
    return 0;
  end Main;
end Program;
