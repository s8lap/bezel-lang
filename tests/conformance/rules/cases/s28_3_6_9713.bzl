//! case: s28_3_6_9713
//! doc: spec
//! section: 28.3.6
//! title: a nullable IEnumerable parameter returned under an unmarked nullable return is rejected
//! rule: Returning a **borrow** — a bare field or property read, a plain parameter, a captured binding —
//!   is a compile error
//! cites: 28.3.6, 28.3.5
//! expect: reject
//! diagnostic: borrow
//! notes: Harvested from the #9783 review (r43-rev-c231-9783, probe r03). The mint-announcing head is read
//!   with its nullability stripped, so IEnumerable<int>? is the same head as IEnumerable<int>; the
//!   plain parameter `seq` is a borrow. Base: heap-use-after-free.
module Conf;

public class Program
  public static method P(seq: IEnumerable<int>?): IEnumerable<int>? => seq;

  public static method Main(): int
    var bad := 0;
    for var i in 0 ..< 200 do
      var xs: Array<int> := [3, 1, 4];
      var q: IEnumerable<int>? := xs.Where(lambda(x) => x > 1);
      var r := P(q);
      if r!.Count() <> 2 then bad += 1; end if;
    end for;
    Console.WriteLine(bad);
    return 0;
  end Main;
end Program;
