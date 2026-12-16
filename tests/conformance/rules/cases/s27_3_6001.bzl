//! case: s27_3_6001
//! doc: spec
//! section: 27.3
//! title: a Where predicate whose body is an int is rejected: its return type does not convert to bool
//! rule: the body is typed, and its inferred return type must equal the target's return slot or implicitly convert to
//!   it
//! cites: 5, 5.1, 14.5
//! expect: reject
//! diagnostic: return
//! notes: Harvested from the #9862 review (rev-m03, producer probes l5_9869 and l5_10581, which are the same
//!   program). stdlib §5 declares Where's predicate return slot as bool; §5.1 lists no conversion from int to
//!   bool. The accepting twin is s27_3_6002.
module Conf;
// trace: Where's formal is (string) -> bool, so the lambda's inferred return type must equal bool or implicitly convert
// to it. The body s.Length is an int, and 5.1 admits no implicit conversion from int to bool, so the call is a
// compile error at the lambda. Deletion test: s.Length > 0 compiles (the twin).

public class Program
  public static method Main()
    using var names: Array<string> := ["ab", "cde"];
    using var q := names.Where(lambda(s: string) => s.Length);
    Console.WriteLine(q.Count());
  end Main;
end Program;
