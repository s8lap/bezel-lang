// The ASan canary - a program that leaks ON PURPOSE.
//
// WHY THIS PROGRAM EXISTS.  scripts/ownership_gen/run.py compiles every
// generated cell with `bezelc --sanitize=address` and reads the cells that
// come back CLEAN as "no leak, no memory error".  A build that silently
// lost its sanitizer support would compile every cell WITHOUT
// instrumentation, so every leak and every use-after-free would read as
// `clean`, `diff.py` would find no failing move and exit 0, and the gate
// would pass a build it never measured.  run.py therefore compiles THIS
// program first and refuses to run without a reported leak.
//
// WHY IT IS STABLE.  The leak is a property of the PROGRAM, not of the
// ownership machinery this campaign (#9543) is changing: the block comes
// from libc's `malloc` through an FFI declaration (spec §32.1), and
// nothing in Bezel owns it, so nothing can release it.  Every Bezel-level
// leak in the baseline rides on a DEFECT the campaign will fix - a canary
// built on one of those would stop leaking exactly when the campaign
// succeeds, and would then abort a run that measured the fix.  This one
// cannot be fixed by the campaign.
//
// WHAT IT DOES.  One 64-byte malloc, never freed; the pointer dies with
// the frame, so LeakSanitizer sees an unreachable block at exit and
// reports "64 byte(s) leaked in 1 allocation(s)" and exits 86 (run.py's
// LEAK_EXIT).  Compiled WITHOUT `--sanitize=address` the same program
// exits 0 with no report - that difference is the whole check.
module Canary;

import System.Interop;

extern "libc"
  public method malloc(size: int): Ptr<byte>;
end;

class Prog
  public static method Leak(): int
    var p := malloc(64);
    return 0;
  end Leak;

  public static method Main(): int
    _ := Leak();
    Console.WriteLine("canary");
    return 0;
  end Main;
end Prog;
