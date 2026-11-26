//! case: s29_11_9945
//! doc: spec
//! section: 29.11
//! title: an enumerable-typed loop variable that is an element of a traced sequence carries no provenance
//! rule: an enumerable-typed loop variable that is itself an *element* of a traced sequence carries no provenance from that sequence, its own elements having a different owner
//! cites: 29.11
//! expect: quiet
//! notes: Harvested from the F2 #3302 review (r43-c85-f2-3302 quiet_enumerable_element_of_sequence). The sequence `Rows()` roots at an iterator with an enumerator-owned yield, but `row` is an element of it whose own elements (the Probes) have a different owner, so `row.First()` is silent.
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
  public static method Rows(): IEnumerable<Array<Probe>>
    using var one := new Probe(1);
    var xs: Array<Probe> := [one];
    yield return xs;
  end Rows;

  public static method Use()
    for var row in Rows() do
      var r := row.First();
      Console.WriteLine(r.Id);
    end;
  end Use;
end Program;
