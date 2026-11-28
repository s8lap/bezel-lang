//! case: s28_11_9531
//! doc: spec
//! section: 28.11
//! title: a borrow of an owning-match payload may not be pushed onto a borrowing stack outside the arm
//! rule: stored into a collection that provably outlives that scope
//! cites: 28.11, 28.3.8, 35.5
//! expect: reject
//! diagnostic: outlives
//! issue: 9723
//! notes: Harvested from the #9723 reviews (old/p16; heap-use-after-free on the pre-fix base, 200/200). A Stack<Box> is a borrowing collection
//!   (stdlib 4.14: it stores the reference). b is an owned local of the arm body's scope (35.5), a scope-bound binding, and st is a local
//!   of strictly wider scope, so the store is rejected at Push.
module Conf;

public class Box
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Box;

public choice Slot Empty, Has(owned b: Box);
end Slot;

public class Program
  public static method Main()
    var st := new Stack<Box>();
    var i := 0;
    while i < 200 do
      var o := Slot.Has(new Box(i));
      case move o of
        Has(b) => st.Push(b),
        Empty => ()
      end case;
      i := i + 1;
    end;
    var total := 0;
    while st.Count > 0 do total := total + st.Pop().v; end;
    Console.WriteLine(total);
  end Main;
end Program;
