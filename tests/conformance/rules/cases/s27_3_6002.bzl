//! case: s27_3_6002
//! doc: spec
//! section: 27.3
//! title: a Where predicate whose body is a comparison is admitted and filters
//! rule: the body is typed, and its inferred return type must equal the target's return slot or implicitly convert to
//!   it
//! cites: 5, 5.1
//! expect: run
//! stdout: 2
//! notes: Harvested from the #9862 review (rev-m03, producer probe l5_10582). The accepting twin of s27_3_6001: the
//!   smallest legal edit (s.Length becomes s.Length > 0) makes the inferred return type bool, which equals the
//!   slot.
module Conf;
// trace: Both strings have Length > 0, so the predicate is true for both and Count() is 2.

public class Program
  public static method Main()
    using var names: Array<string> := ["ab", "cde"];
    using var q := names.Where(lambda(s: string) => s.Length > 0);
    Console.WriteLine(q.Count());
  end Main;
end Program;
