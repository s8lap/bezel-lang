//! case: s29_11_9941
//! doc: spec
//! section: 29.11
//! title: a yield that reaches a frame-owned binding only through an indexer is silent
//! rule: A yield that reaches a frame-owned binding only through a field, an indexer, or an iteration variable — `yield return seen[i];`
//! cites: 29.11, 28.6
//! expect: quiet
//! notes: Harvested from the F2 #3302 review (r43-c85-f2-3302 quiet_yield_through_indexer). The silent-roots table's fourth row (a chosen silence): `seen[i]` reaches the frame-owned `seen` only through an indexer, whose slots borrow the parameter's elements.
module Conf;

public class Probe
  public readonly property Id: int;

  public constructor(id: int)
    Id := id;
  end constructor;

  destructor
    Console.WriteLine($"disposed {Id}");
  end destructor;
end Probe;

public class Program
  public static method Pick(docs: Array<Probe>): IEnumerable<Probe>
    using var seen := new Array<Probe>();
    for var d in docs do
      seen.Add(d);
    end;
    var i := 0;
    while i < seen.Count do
      yield return seen[i];
      i++;
    end;
  end Pick;

  public static method Use()
    using var a := new Probe(1);
    var docs: Array<Probe> := [a];
    var r := Pick(docs).First();
    Console.WriteLine(r.Id);
  end Use;
end Program;
