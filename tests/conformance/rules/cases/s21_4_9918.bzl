//! case: s21_4_9918
//! doc: spec
//! section: 21.4
//! title: an int? element is lifted into a long? annotation: a present value converts, null stays
//!   null
//! rule: `S?` implicitly converts to `T?` whenever `S` implicitly converts to `T` — a present value
//!   converts by the underlying conversion, `null` converts to `null` (`int?` → `long?`)
//! cites: 21.4, 5.1
//! expect: run
//! output: 1
//!   99
//!   -3
//! issue: 9988
//! notes: Array<int?> yields int? elements (stdlib 4.1). The annotation long? is implicitly
//!   convertible from int? by the lifting rule (5.1), so the loop is admitted: 1 -> 1L, null ->
//!   null (so ?? 99L selects 99L), -3 -> -3L. Pinned by #9988, where the lifted conversion was
//!   malformed IR.
module Conf;
// trace: elements 1, null, -3 (int?); each lifts to long? by 5.1: 1L, null, -3L
// trace: x ?? 99L is the present value when non-null, else 99: prints 1, 99, -3

public class Program
  public static method Main()
    var a := new Array<int?>();
    a.Add(1);
    a.Add(null);
    a.Add(-3);
    for var x: long? in a do
      Console.WriteLine(x ?? 99L);
    end;
  end Main;
end Program;
