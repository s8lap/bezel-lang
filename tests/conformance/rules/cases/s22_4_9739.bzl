//! case: s22_4_9739
//! doc: spec
//! section: 22.4
//! title: a string recipient is read after `if A or not Call(out var s) then return`: the call ran
//! rule: an inline `out` variable counts as assigned only on control-flow paths where the
//!   introducing call was actually evaluated
//! cites: 22.4, 7.9
//! expect: run
//! stdout: made
//! notes: Harvested from the #9750 review (r43-rev-c230ff-9750, probe
//!   D09_or_not_guard_read_after_REJECT, which is an ACCEPT despite its file name).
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
    if No() or not TryMake(true, out var s) then return 1; end;
    Console.WriteLine(s);
    return 0;
  end Main;
end Program;
