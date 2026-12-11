//! case: s7_5_9603
//! doc: spec
//! section: 7.5
//! title: a ?. call on Console.Out writes as the dot call does and a local argument is usable
//!   afterwards
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 7.5, 28.3
//! expect: run
//! stdout: item0item0
//! notes: Harvested from rev-m108 (s7_5_CAND1; picked fix for the ?. spelling of a Console.Out
//!   call). Twin of the dot spelling in the same program.
module Conf;
// trace: s = "item0". Console.Out is non-null, so ?.Write(s) performs the access and writes
//   "item0"; the dot call then writes "item0": output "item0item0" (no newline).

public class Program
  public static method Main()
    var s := $"item{0}";
    Console.Out?.Write(s);
    Console.Out.Write(s);
  end Main;
end Program;
