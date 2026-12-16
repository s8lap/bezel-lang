//! case: s27_3_6003
//! doc: spec
//! section: 27.3
//! title: a Where predicate whose body returns a bool-typed local is admitted
//! rule: the body is typed, and its inferred return type must equal the target's return slot or implicitly convert to
//!   it
//! cites: 5, 5.1
//! expect: run
//! stdout: 2
//! notes: Harvested from the #9862 review (rev-m03, reviewer probe m3_9862_bool_local). The shape the fix could have
//!   over-rejected: the predicate's return type is inferred from a local rather than written inline.
module Conf;
// trace: The block body binds ok := s.Length > 0 and returns it; the inferred return type is bool, equal to the slot.
// Both strings have Length > 0: Count() = 2.

public class Program
  public static method Main()
    using var names: Array<string> := ["ab", "cde"];
    using var q := names.Where(lambda(s: string) => do
      var ok: bool := s.Length > 0;
      return ok;
    end);
    Console.WriteLine(q.Count());
  end Main;
end Program;
