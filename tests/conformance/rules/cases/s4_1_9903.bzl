//! case: s4_1_9903
//! doc: spec
//! section: 4.1
//! title: a typed-binding arm whose when guard is the bound int is rejected
//! rule: Conditions of `if`/`elif` and `while`, and a `case`/`catch` arm's `when` guard ([§19.4](#sec-guards)), require `bool`.
//! cites: 4.1, 19.4, 21.2
//! expect: reject
//! diagnostic: guard condition must be `bool`
//! issue: 10043
//! notes: Harvested from the #10043 review (rev-c25, probe p_isguard, second line; written fresh from 4.1). The typed binding `var q: int` narrows o, and the guard `q` is that int, so it is no bool. One error ground. Accepting twin: s4_1_9905.
module Conf;
// trace: the arm binds q: int and its guard is q, an int, so the guard is rejected

public class Program
  public static method Main()
    var o: Object := 3;
    var s := (case o of var q: int when q => 1, _ => 2);
    Console.WriteLine(s.ToString());
  end Main;
end Program;
