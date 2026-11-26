//! case: s7_5_9942
//! doc: spec
//! section: 7.5
//! title: a null-conditional Remove over an ICollection yields bool? and removes the first equal element
//! rule: The result type is always nullable:
//! cites: 7.5, stdlib 4.1
//! expect: run
//! output: True 2
//! issue: 4704
//! notes: Harvested from the #8679 review (r43-rev-m164-8679, probe reject_nullcond_remove). `Remove(item)` of
//!   ICollection<T> returns `bool` (stdlib 4.1), so `c?.Remove(8)` is a `bool?` (7.5: the result type is always
//!   nullable) holding True when the element was removed. KNOWN DIVERGENCE (#4704, the #853 fence class): the
//!   compiler refuses the member through the polymorphic interface; no spec sentence refuses it.
module Conf;

public class Program
  public static method Main()
    var a: Array<int> := [7, 8, 9];
    var c: ICollection<int>? := a;
    var r := c?.Remove(8);
    Console.WriteLine($"{r ?? false} {a.Count}");
  end Main;
end Program;
