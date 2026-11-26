//! case: s31_4_9944
//! doc: spec
//! section: 31.4
//! title: a derived exception's own ToString override is not sealed and reaches both ToString and a hole
//! rule: a derived class may override further, as any class may ([§12.4](#sec-sealing) — the override is not `sealed`)
//! cites: 31.4, 12.4, 8.5, 18.5
//! expect: run
//! output: rendering
//!   LOUD:boom
//!   rendering
//!   LOUD:boom
//! notes: Harvested from the F2 #3302 review (r43-c85-f2-3302 run_tostring_user_override_wins_and_is_not_pure).
//!   The member is not pure (31.4), so an override that writes to Console must compile, and it is
//!   dispatched virtually by both `ex.ToString()` and the interpolation hole `{ex}` (8.5, 18.5), reached
//!   through the base-typed parameter. Each call prints "rendering" then the returned string.
module Conf;

public class LoudError: Exception
  public constructor(message: string)
    base(message);
  end constructor;

  public override method ToString(): string
    Console.WriteLine("rendering");
    return $"LOUD:{Message}";
  end ToString;
end LoudError;

public class Program
  private static method Report(ex: Exception)
    Console.WriteLine(ex.ToString());
    Console.WriteLine($"{ex}");
  end Report;

  public static method Main()
    using var e := new LoudError("boom");
    Report(e);
  end Main;
end Program;
