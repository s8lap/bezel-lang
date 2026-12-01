//! case: s4_1_9904
//! doc: spec
//! section: 4.1
//! title: a case arm whose when guard is a bool? is rejected
//! rule: Conditions of `if`/`elif` and `while`, and a `case`/`catch` arm's `when` guard ([§19.4](#sec-guards)), require `bool`.
//! cites: 4.1, 19.4, 21.2
//! expect: reject
//! diagnostic: guard condition must be `bool`
//! issue: 10043
//! notes: Harvested from the #10043 review (rev-c25, probe guard_bool_nullable_reject; written fresh from 4.1 and 7.11). The guard requires bool, and a bool? is not a bool (a nullable bool is not usable in a boolean position, 7.11). One error ground. Accepting twin: s4_1_9905 (the explicit `n = true` comparison).
module Conf;
// trace: the guard `n` is a bool?; it requires bool

public class Program
  public static method Main()
    var k := 3;
    var n: bool? := null;
    case k of
      var t when n => Console.WriteLine("a"),
      _ => Console.WriteLine("b")
    end case;
  end Main;
end Program;
