//! case: s17_4_0914
//! doc: spec
//! section: 17.4
//! title: a function value narrowed by as from a per-iteration holder's Object field outlives it in a Queue
//! rule: Where the target is a function type, which is runtime-managed, the result carries no ownership
//!   borrow: … its source set is the one §28.3's Provenance clauses give it — by clause 5, the empty set
//!   when it is narrowed from `Object` or from a bare type parameter.
//! cites: 28.3, 28.9
//! expect: run
//! stdout: 400
//! issue: 10006
//! notes: v0.362 clarification (#10006, ruled 2026-12-01). The as-result is not a borrow of the
//!   per-iteration `h`, so its store into the outer queue is admitted. The Task<Object> spelling of the
//!   same rule is s30_5_5401.
module Conf;

type Fn := (int) -> int;

public class Holder
  public o: Object;
  public constructor(v: Object)
    o := v;
  end constructor;
end Holder;

public class Program
  public static method Main()
    var q := new Queue<Fn>();
    for var i in 0..<200 do
      using var h := new Holder(lambda(x: int) => x + 1);
      q.Enqueue((h.o as Fn)!);
    end for;
    var sum := 0;
    while q.Count > 0 do
      var f := q.Dequeue();
      sum += f(1);
    end while;
    Console.WriteLine(sum);
  end Main;
end Program;
