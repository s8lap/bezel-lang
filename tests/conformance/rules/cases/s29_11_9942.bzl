//! case: s29_11_9942
//! doc: spec
//! section: 29.11
//! title: a terminal accessor over a grouping of a concrete-collection root stays silent
//! rule: **They are pass-through nodes, never roots: the verdict is always the root's** — a materializer or a grouping over a concrete-collection root stays silent
//! cites: 29.11, 28.11
//! expect: quiet
//! notes: Harvested from the F2 #3302 review (r43-c85-f2-3302 quiet_groupby_concrete_root). The IGrouping `g` is a pass-through node whose root is the concrete `docs` array, so the verdict is silent. Twin: s29_11_0008 (the same chain over a minting root warns).
module Conf;

class Probe
  public readonly property Id: int;

  public constructor(id: int)
    Id := id;
  end constructor;

  destructor
    Console.WriteLine($"disposed {Id}");
  end destructor;
end Probe;

public class Program
  public static method Use()
    using var a := new Probe(1);
    using var b := new Probe(2);
    var docs: Array<Probe> := [a, b];
    for var g in docs.GroupBy(lambda(p) => p.Id) do
      var r := g.First();
      Console.WriteLine(r.Id);
    end;
  end Use;
end Program;
