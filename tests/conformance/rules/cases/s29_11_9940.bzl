//! case: s29_11_9940
//! doc: spec
//! section: 29.11
//! title: an unmarked using var initialized from a borrow is a re-borrow, not an adopting yield
//! rule: an unmarked `using var` initialized from a borrow assumes no disposal obligation ([§28.10](#sec-using-var)) and
//!     yielding its name is an ordinary re-borrow, not an adopting yield
//! cites: 29.11, 28.10
//! expect: quiet
//! notes: Harvested from the F2 #3302 review (r43-c85-f2-3302 quiet_borrow_init_using_var). The dominant filter-and-project shape: `d` is bound from the parameter's element, so the iterator frame owns nothing and its yield is a re-borrow (29.11); a rule keyed on the `using var` keyword would warn. Twin: s29_11_9946 (the same shape over an owned fresh producer warns).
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
  public static method Visible(docs: Array<Probe>): IEnumerable<Probe>
    var i := 0;
    while i < docs.Count do
      using var d := docs[i];
      yield return d;
      i++;
    end;
  end Visible;

  public static method Use()
    using var seed := new Probe(1);
    var docs: Array<Probe> := [seed];
    var r := Visible(docs).First();
    Console.WriteLine(r.Id);
  end Use;
end Program;
