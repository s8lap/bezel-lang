//! case: s3_2_8901
//! doc: spec
//! section: 3.2
//! title: assigning a class field's [2]string? to a local copies the value,
//!   and both copies read the string
//! rule: A **value type** is copied on assignment; each variable holds an
//!   independent value.
//! cites: 3.2, 15.1
//! expect: run
//! output: n=1380
//! issue: 10189
//! notes: Harvested from the rev-elemown-3 review (corpus-candidates,
//!   class_field_assign_local). Control for #10189's [N]string? element
//!   ownership family (a clean base-and-tip run): the printed sum reads the
//!   slot's string after the copy or store, so a lost store or a
//!   prematurely freed string changes or crashes the output; a leak is not
//!   observable here, the corpus has no leak oracle.
module Conf;
// trace: h.F is ["h{k}", null]. v := h.F copies the array value (the quoted rule), so v[0] is "h{k}" and h.F[0] is still "h{k}": both reads add len("h{k}"). Over k = 0..199 the string "h{k}" has length 2 for k < 10, 3 for 10 <= k < 100 and 4 for 100 <= k < 200, so the sum of lengths is 10*2 + 90*3 + 100*4 = 690. Each iteration adds this length twice (two reads of the same string), so n = 2 * 690 = 1380.

class H(a: string)
  public F: [2]string? := [a, null];
end H;

public class Program
  public static method Main()
    var n := 0;
    for var k in 0..<200 do
      var h := new H($"h{k}");
      var v: [2]string? := [null, null];
      v := h.F;
      n := n + (v[0]?.Length ?? 0) + (h.F[0]?.Length ?? 0);
    end;
    Console.WriteLine($"n={n}");
  end Main;
end Program;
