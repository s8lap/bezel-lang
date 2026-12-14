//! case: s2_7_9903
//! doc: spec
//! section: 2.7
//! title: the own module's name qualifies its own declaration when the name is a stdlib type
//! rule: 2. **Otherwise, match the longest dotted prefix of the chain against an imported
//!   module's full name** (or the current module's). The remainder then resolves against that
//!   module's public declarations — and §2.3 (spec line 164): "All other library modules require
//!   explicit `import`."
//! cites: 2.7, 2.3, 2.2
//! expect: quiet
//! notes: Harvested from the queued item of the r46-rev-10703 review (the coordinator's
//!   queue-10703-corpus-gap.md). THE SPEC'S VERDICT: the program COMPILES and the compiler says
//!   NOTHING — the `quiet` expectation, which asserts the silence the queued item names ("silent
//!   under the PRODUCTION set").
//!   THE DECIDING SENTENCES: §2.7 rule 2 (spec line 201) "**Otherwise, match the longest dotted
//!   prefix of the chain against an imported module's full name (or the current module's). The
//!   remainder then resolves against that module's public declarations", and §2.3 (spec line 164)
//!   "All other library modules require explicit `import`." — `Path` is documented in stdlib §7.4
//!   (`System.IO`), and `System.IO` is not among §2.3's auto-imported modules, so `Path` is not an
//!   always-available bare name; the current module's own name is therefore the qualifier, and
//!   `Nope` resolves against the module's own public declaration.
//!   THE SHAPE IS A LIBRARY on purpose: a program shape (one with a `method Main`) cannot carry
//!   the `quiet` expectation, and the silence is what the queued item is about.
//!   MEASURED on the staging tip 0e6959780 (bezelc r43-c81a9e5f-890-g0e6959780): compiled as a
//!   library with `-c`, rc=0, and the compile log is EMPTY — no warning, no note.
//!   THE DELETION TEST: the same program with the class `Nope` DELETED is REFUSED, rc=1, with the
//!   diagnostic "unresolved type name `Path`" — so the qualifier really does resolve against the
//!   module's own declarations, and the row does not rest on a spelling the compiler happens to
//!   accept.
//!   THE OVERLAP, STATED: §2.7's own-module-qualifier-in-a-type-position shape is already covered
//!   by s2_7_9732 (a module named `ModX`). What this row adds is the NAME: a module whose name is
//!   a DOCUMENTED standard-library type of a module that needs an explicit `import`. The #10703
//!   review measured the companion shape: with the module named `Math` — an always-available type
//!   of the auto-imported `System` — the same chain is refused at a chain-head position (that
//!   refusal is s2_7_9738), while at a chain-head position this module's name is ADMITTED. The
//!   admitted chain-head form DEGRADES in the compiler (the `internal:` #2434 / #3079 warnings: the
//!   qualified read does not lower to a value), so that shape cannot be a clean corpus row; the
//!   degradation is reported to the coordinator as a compiler defect.
module Path;
// trace: §2.7 rule 2 (spec line 201): "**Otherwise, match the longest dotted prefix of the chain
// against an imported module's full name (or the current module's). The remainder then resolves
// against that module's public declarations". `Path` is documented in stdlib §7.4 (System.IO), and
// §2.3 (spec line 164) says "All other library modules require explicit `import`", so `Path` is not
// an always-available bare name; the current module's own name is the qualifier, and `Nope`
// resolves against the module's own public declaration. The program compiles and says nothing.
public class Nope
end Nope;
public class Use
  public static method Get(): int
    var x: Path.Nope;
    return 0;
  end Get;
end Use;
