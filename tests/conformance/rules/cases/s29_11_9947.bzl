//! case: s29_11_9947
//! doc: spec
//! section: 29.11
//! title: consuming each element inside the loop body that borrows it is the remedy and draws no warning
//! rule: What does remedy it: consuming each element inside the loop body that borrows it (the borrow is valid until the next advance
//! cites: 29.11, 29.2
//! expect: quiet
//! notes: Harvested from the F2 #3302 review (r43-c85-f2-3302 quiet_for_body_remedy_adopting). The same adopting iterator as s29_11_9946 consumed by a `for` whose body uses each borrow while it is valid: no terminal accessor, no warning.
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
  public static method Hold(n: int): IEnumerable<Probe>
    var i := 0;
    while i < n do
      using var p := new Probe(i);
      yield return p;
      i++;
    end;
  end Hold;

  public static method Use()
    for var q in Hold(3) do
      Console.WriteLine(q.Id);
    end;
  end Use;
end Program;
