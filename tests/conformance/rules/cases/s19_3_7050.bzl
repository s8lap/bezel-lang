//! case: s19_3_7050
//! doc: spec
//! section: 19.3
//! title: a type pattern naming its exact type over a value scrutinee always matches
//! rule: Type patterns without binding: `string`, `int`, `Dog`. ... over a
//!   non-nullable value scrutinee a type pattern naming its exact type always matches
//! cites: 19.3, 8.2, 12.7
//! expect: run
//! output: 1
//! notes: Harvested from the #11371 review's corpus-candidates
//!   (p47_type_pattern_user_record_control). The scrutinee is a record, so it
//!   is an unboxed value-typed scrutinee: the type pattern is a static test and
//!   the value's runtime and static type coincide, so a pattern naming the
//!   scrutinee's exact type always matches and the typed-binding arm is the one
//!   selected.
module Conf;
import System;
public record Pt(X: int) end Pt;
public class Program
  public static method Main(): int
    var p := new Pt(1);
    var n := 0;
    case p of
      var q: Pt => do n := n + 1; end,
      _ => do n := n + 10; end
    end case;
    Console.WriteLine(n);
    return 0;
  end Main;
end Program;
