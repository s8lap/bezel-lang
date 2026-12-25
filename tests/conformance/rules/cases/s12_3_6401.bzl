//! case: s12_3_6401
//! doc: spec
//! section: 12.3
//! title: base.ToString and base.GetHashCode reach the base class's own overrides
//! rule: Inside a derived member, `base.Name(...)` calls the base class's
//!   implementation, bypassing virtual dispatch.
//! cites: 12.3, 8.5
//! expect: run
//! output: B1str
//!   22
//! notes: Harvested from the rv-9203 review's corpus candidate
//!   basetostring.bzl, trimmed to the two base calls it is about: the
//!   dictionary and the record R the program also used are dropped, and the
//!   class S keeps the base call in its own method. B1 overrides ToString and
//!   GetHashCode, and S overrides both too; the base calls reach B1's
//!   implementations, so the two lines are B1str and 22 and not S's own
//!   overrides.
module M;

public class B1
  public override method ToString(): string => "B1str";
  public override method GetHashCode(): int => 22;
end B1;

public class S: B1
  public method Mk()
    Console.WriteLine(base.ToString());
    Console.WriteLine(base.GetHashCode());
  end Mk;
end S;

public class Program
  public static method Main()
    using var s := new S();
    s.Mk();
  end Main;
end Program;
