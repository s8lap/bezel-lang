//! case: s15_1_2_6403
//! doc: spec
//! section: 15.1.2
//! title: an inline array of records equals a literal of the same records
//! rule: Two inline-array values of the same type are equal iff their elements
//!   are pairwise equal under the element type's equality.
//! cites: 15.1.2, 15.4
//! expect: run
//! output: 3780
//! notes: Harvested from the coordinator's program
//!   /mnt/fast/probe-out/n11361/g1.bzl, named in the brief for #11361. The
//!   unused static method F of that program is dropped here; nothing else is
//!   changed. Tg is a record of one string, so the element type's equality is
//!   content equality: the array's first element carries own + "q" and the
//!   literal's first element carries the same string through h.G(), and the
//!   second elements are the same string through new Tg(own). Both comparisons
//!   are therefore true, so Run returns 11 + (length of own + 1) + length of
//!   own, that is 12 + 2 * length of own, and the 200 iterations sum to
//!   12 * 200 + 2 * (200 + 490) = 3780, the 490 being the total digit count
//!   of 0..199.
module M;

import System;

public record Tg(S: string);

public class Hd
  public T: Tg;

  public constructor(s: string)
    T := new Tg(s);
  end constructor;

  public method G(): Tg => T;
end Hd;

public class Program
  public static method Run(i: int): int
    var own: string := $"o{i}";
    var n := 0;
    using var h := new Hd(own + "q");
    var x: [2]Tg := [h.T, new Tg(own)];
    if x = [h.G(), new Tg(own)] then n := 1; end;
    if x = [h.T, new Tg(own)] then n := n + 10; end;
    n := n + h.T.S.Length;
    return n + own.Length;
  end Run;

  public static method Main(): int
    var t := 0;
    for var i in 0..<200 do t := t + Program.Run(i); end;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
