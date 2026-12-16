//! case: s14_5_6001
//! doc: spec
//! section: 14.5
//! title: a SelectMany selector whose body is an int reaches no IEnumerable instantiation and is rejected
//! rule: an argument whose type reaches no instantiation of `G` makes the candidate inapplicable
//! cites: 5, 27.3
//! expect: reject
//! diagnostic: inapplicable
//! notes: Harvested from the #10579 review (rev-m03, producer probe l5_10579). stdlib §5 declares SelectMany's
//!   selector return slot as IEnumerable<U> with U free, so §14.5 unifies the selector's return type against it;
//!   int implements no IEnumerable. The accepting twin is s14_5_6002.
module Conf;
// trace: SelectMany<U>(selector: (T) -> IEnumerable<U>) at T = int: the lambda's return slot is unified against
// IEnumerable<U>; the body 5 has type int, which reaches no instantiation of IEnumerable, so the candidate is
// inapplicable and the call has no applicable method: a compile error. Deletion test: the twin's selector
// returns an Array<int> and compiles.

public class Program
  public static method Main()
    using var a: Array<int> := [3, 1, 2];
    using var q := a.SelectMany(lambda(x: int) => 5);
    for var s in q do
      Console.WriteLine(s);
    end for;
  end Main;
end Program;
