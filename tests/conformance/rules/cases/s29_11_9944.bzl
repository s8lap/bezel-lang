//! case: s29_11_9944
//! doc: spec
//! section: 29.11
//! title: a terminal accessor over an iterator called through a function value stays silent
//! rule: An indirectly-called iterator — through a function value or virtual dispatch | Forced | The `directly-called` bound
//! cites: 29.11, 22.13
//! expect: quiet
//! notes: Harvested from the F2 #3302 review (r43-c85-f2-3302 quiet_indirect_function_value). `Hold` yields an adopting local (it warns when called directly, twin s29_11_9946), but the call through `make` is statically untracked, so the accessor is silent.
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
    var make: (int) -> IEnumerable<Probe> := lambda(n) => Hold(n);
    var q := make(2).First();
  end Use;
end Program;
