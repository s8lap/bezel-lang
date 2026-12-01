//! case: s4_1_9905
//! doc: spec
//! section: 4.1
//! title: a when guard that is bool by form is admitted: a narrowed conjunction, a comparison, a negation
//! rule: Conditions of `if`/`elif` and `while`, and a `case`/`catch` arm's `when` guard ([§19.4](#sec-guards)), require `bool`.
//! cites: 4.1, 19.4, 21.2
//! expect: run
//! output: a
//!   c
//!   f
//! issue: 10043
//! notes: Harvested from the #10043 review (rev-c25, probe guard_bool_forms_narrow_controls; written fresh
//!   from 4.1). The accepting twin of s4_1_9900 to s4_1_9904: guards of type bool by their form, a
//!   conjunction whose left operand narrows a nullable, an equality with a bool? operand, and a
//!   negated call, all pass and select their arms by value.
module Conf;
// trace: case 1: bx is non-null and bx.Ok is true, so the guard is true: "a". case 2: n = true with n true
// trace: holds: "c". case 3: Ok() is true, so not Ok() is false and the guard fails: "_" arm "f"

public class Box
  public Ok: bool := true;
end Box;

public class Program
  static method Ok(): bool => true;

  public static method Main()
    var bx: Box? := new Box();
    var k := 3;
    var n: bool? := true;
    case k of
      var t when bx <> null and bx.Ok => Console.WriteLine("a"),
      _ => Console.WriteLine("b")
    end case;
    case k of
      var t when n = true => Console.WriteLine("c"),
      _ => Console.WriteLine("d")
    end case;
    case k of
      var t when not Ok() => Console.WriteLine("e"),
      _ => Console.WriteLine("f")
    end case;
  end Main;
end Program;
