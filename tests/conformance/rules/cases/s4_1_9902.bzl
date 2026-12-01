//! case: s4_1_9902
//! doc: spec
//! section: 4.1
//! title: a record-pattern arm whose when guard is an int is rejected
//! rule: Conditions of `if`/`elif` and `while`, and a `case`/`catch` arm's `when` guard ([§19.4](#sec-guards)), require `bool`.
//! cites: 4.1, 19.4, 21.2
//! expect: reject
//! diagnostic: guard condition must be `bool`
//! issue: 10043
//! notes: Harvested from the #10043 review (rev-c25, probe p_record, first half; written fresh from 4.1). The destructuring arm binds x: int, and an int is no condition: there is no implicit conversion from int to bool (4.1). One error ground. Accepting twin: s4_1_9905.
module Conf;
// trace: the guard `x` is an int; the guard requires bool

public record Pt(X: int, Y: int);

public class Program
  public static method Main()
    var p := new Pt(1, 2);
    case p of
      Pt(var x, var y) when x => Console.WriteLine("a"),
      _ => Console.WriteLine("b")
    end case;
  end Main;
end Program;
