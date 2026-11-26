//! case: s29_11_9946
//! doc: spec
//! section: 29.11
//! title: a terminal accessor over an iterator adopting an owned using var local draws the provenance warning
//! rule: **adopting** — an unmarked read of a **name** denoting a binding the iterator's own frame **owns**: an owned local, a `using var` holding an owned value
//! cites: 29.11, 29.2
//! expect: warn
//! diagnostic: provenance
//! notes: Harvested from the F2 #3302 review (r43-c85-f2-3302 quiet_for_body_remedy_adopting, its unremedied form). The warning twin of s29_11_9940 and s29_11_9944: the same yield shape with an owned initializer is adopting, so the accessor draws the warning (the element is disposed on `First`'s return).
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
  public static method Hold(n: int): IEnumerable<Probe>
    var i := 0;
    while i < n do
      using var p := new Probe(i);
      yield return p;
      i++;
    end;
  end Hold;

  public static method Main()
    var q := Hold(2).First();
  end Main;
end Program;
