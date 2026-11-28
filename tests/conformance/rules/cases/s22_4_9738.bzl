//! case: s22_4_9738
//! doc: spec
//! section: 22.4
//! title: a string recipient is read after `if not (A and Call(out var s)) then return`: the call ran
//! rule: an inline `out` variable counts as assigned only on control-flow paths where the
//!   introducing call was actually evaluated
//! cites: 22.4, 7.9
//! expect: run
//! stdout: made
//! notes: Harvested from the #9750 review (r43-rev-c230ff-9750, probe
//!   D04_not_and_return_read_ACCEPT; the receiver is a non-nullable string, so a path where
//!   the call did not run would be an unassigned-read error).
module Conf;

public class Program
  public static method Yes(): bool
    return true;
  end Yes;

  public static method No(): bool
    return false;
  end No;

  public static method TryMake(ok: bool, out s: string): bool
    s := "made";
    return ok;
  end TryMake;

  public static method Main(): int
    if not (Yes() and TryMake(Yes(), out var s)) then return 1; end;
    Console.WriteLine(s);
    return 0;
  end Main;
end Program;
