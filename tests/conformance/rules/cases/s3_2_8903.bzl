//! case: s3_2_8903
//! doc: spec
//! section: 3.2
//! title: a [2]string? local declared without an initializer and assigned a
//!   method result holds a copy of it
//! rule: A **value type** is copied on assignment; each variable holds an
//!   independent value.
//! cites: 3.2, 15.1, 7.9
//! expect: run
//! output: n=1380
//! issue: 10189
//! notes: Harvested from the rev-elemown-3 review (corpus-candidates,
//!   declare_then_assign_getter). Control for #10189's [N]string? element
//!   ownership family (a clean base-and-tip run): the printed sum reads the
//!   slot's string after the copy or store, so a lost store or a
//!   prematurely freed string changes or crashes the output; a leak is not
//!   observable here, the corpus has no leak oracle.
module Conf;
// trace: Get returns a copy of Tags (value type, the quoted rule); v is a [2]string? local whose slots default to null and is then assigned that copy, so v[0] = c.Tags[0] = "c{k}". Over k = 0..199 the string "c{k}" has length 2 for k < 10, 3 for 10 <= k < 100 and 4 for 100 <= k < 200, so the sum of lengths is 10*2 + 90*3 + 100*4 = 690. Each iteration adds this length twice (two reads of the same string), so n = 2 * 690 = 1380.

class C(a: string)
  public Tags: [2]string? := [a, null];
  public method Get(): [2]string?
    return Tags;
  end Get;
end C;

public class Program
  public static method Main()
    var n := 0;
    for var k in 0..<200 do
      var c := new C($"c{k}");
      var v: [2]string?;
      v := c.Get();
      n := n + (v[0]?.Length ?? 0) + (c.Tags[0]?.Length ?? 0);
    end;
    Console.WriteLine($"n={n}");
  end Main;
end Program;
