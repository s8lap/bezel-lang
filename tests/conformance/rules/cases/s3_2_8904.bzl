//! case: s3_2_8904
//! doc: spec
//! section: 3.2
//! title: a [2]string? returned by a virtual method and bound to a local is
//!   an independent copy
//! rule: A **value type** is copied on assignment; each variable holds an
//!   independent value.
//! cites: 3.2, 15.1, 12.1
//! expect: run
//! output: n=1380
//! issue: 10221
//! notes: Harvested from the rev-elemown-3 review (corpus-candidates,
//!   factory_virtual). Control for #10221's [N]string? element ownership
//!   family (a clean base-and-tip run): the printed sum reads the slot's
//!   string after the copy or store, so a lost store or a prematurely freed
//!   string changes or crashes the output; a leak is not observable here,
//!   the corpus has no leak oracle.
module Conf;
// trace: D.Mk overrides B.Mk and returns [Name, null] with Name = "d{k}". Use(d) dispatches virtually to D.Mk, so v is a copy whose slot 0 is "d{k}" and returns its length; d.Name.Length adds the same length again. Over k = 0..199 the string "d{k}" has length 2 for k < 10, 3 for 10 <= k < 100 and 4 for 100 <= k < 200, so the sum of lengths is 10*2 + 90*3 + 100*4 = 690. Each iteration adds this length twice (two reads of the same string), so n = 2 * 690 = 1380.

public class B
  public virtual method Mk(): [2]string?
    return [$"b", null];
  end Mk;
end B;

class D(a: string): B
  public Name: string := a;
  public override method Mk(): [2]string?
    return [Name, null];
  end Mk;
end D;

public class Program
  public static method Use(b: B): int
    var v := b.Mk();
    return v[0]?.Length ?? 0;
  end Use;
  public static method Main()
    var n := 0;
    for var k in 0..<200 do
      var d := new D($"d{k}");
      n := n + Use(d) + d.Name.Length;
    end;
    Console.WriteLine($"n={n}");
  end Main;
end Program;
