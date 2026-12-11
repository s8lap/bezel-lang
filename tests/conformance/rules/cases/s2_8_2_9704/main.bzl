//! case: s2_8_2_9704
//! doc: spec
//! section: 2.8.2
//! title: an imported generic class's `Dictionary<string, T?>` field holds a value and null
//! rule: An external instantiation behaves identically to a same-module instantiation of the same generic
//!   at the same arguments.
//! cites: 2.8.2, 7.10
//! expect: run
//! output: 42
//!   True
//!   1
//! notes: Harvested from rev-m120 (xm_lib/xm_main). Multi-module: lib.bzl is module Lib, main.bzl imports
//!   it. The source looped 200 times; one pass is kept. Pairs with the same-module rows s7_10_9701
//!   and s7_10_9705.
module App;
// trace: Imported HD<int>: ds is Dictionary<string, int?> (§7.10), ds["k"] := 42, ds["n"] := null, Put adds z. Get() = 42 prints 42. GetN() reads the stored null: `= null` is True. HD<Pt>: the k entry holds Pt(1, "s") and Get()!.X = 1. Lines: 42, True, 1. An external instantiation behaves identically to a same-module one (§2.8.2), so the same-module rows' reading carries over.
import Lib;
public class M
  public static method Main(): int
    using var h := new HD<int>(42);
    h.Put("z", 5);
    using var p := new HD<Pt>(new Pt(1, "s"));
    p.Put("z", new Pt(2, "t"));
    Console.WriteLine($"{h.Get()!}");
    Console.WriteLine(h.GetN() = null);
    Console.WriteLine($"{p.Get()!.X}");
    return 0;
  end Main;
end M;
