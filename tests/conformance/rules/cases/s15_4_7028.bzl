//! case: s15_4_7028
//! doc: spec
//! section: 15.4
//! title: a collection literal compared with a record that declares no operator has no target type
//! rule: A collection literal has no standalone type. It is well-typed only in a
//!   context that provides the target type: a type annotation, or the parameter type of
//!   a method call. ... A collection literal in a position where no target type is
//!   determinable is a compile error:
//! cites: 15.4, 25.2, 8.4
//! expect: reject
//! diagnostic: determinable target type
//! issue: 11319
//! notes: Harvested from the #11319 review's corpus-candidates
//!   (eq_record_no_equals). The record declares no `=` overload, so the
//!   comparison is `a.Equals(b)` and the `Object` slot's parameter type is
//!   not one of the target types that admit a collection literal; no target
//!   type is determinable and the literal is a compile error.
module Conf;
import System;
public record R(X: int) end R;
public class Program
  public static method Main(): int
    var b := new R(1);
    if b = [1] then Console.WriteLine("y"); end if;
    return 0;
  end Main;
end Program;
