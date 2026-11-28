//! case: s28_3_11_9110
//! doc: spec
//! section: 28.3.11
//! title: an element terminal over a fresh IEnumerable disposes it at the end of its statement
//! rule: in which it is produced, after every use of it within that expression has completed
//! cites: 28.3.1, 21.9, 28.2
//! expect: run
//! output: dispose decl
//!   after decl decl
//!   dispose assign
//!   after assign assign
//!   dispose field
//!   after field field
//!   expr
//!   dispose expr
//!   end
//! notes: Harvested from the #9851 review (r43-rev-c276-9851, probe p30_order). Each `new SGen(..)` is
//!   an unbound owned temporary used only as the receiver of First(). In a declaration initializer, an
//!   assignment right-hand side, a field-store right-hand side and an expression statement the full
//!   expression ends with that construct, so the destructor line "dispose X" is written when it ends:
//!   before the next statement for the three stores, and after WriteLine has printed the element for
//!   the expression statement. The elements are strings, which the runtime manages (28.9), so no borrow
//!   of the source outlives its disposal. Order within one thread is fixed by statement order. One-shot
//!   (the base disposes the source before the use and prints the dispose lines first), so it is a
//!   stdout row, not a leak row.
module Conf;

public class SEn: IEnumerator<string>
  private _i: int := 0;
  private _n: int;
  private _v: string;
  public constructor(v: string, n: int) _v := v; _n := n; end constructor;
  public method MoveNext(): bool
    if _i >= _n then return false; end;
    _i := _i + 1;
    return true;
  end MoveNext;
  public property Current: string => _v;
end SEn;

public class SGen: IEnumerable<string>
  private _v: string;
  private _n: int;
  public constructor(v: string, n: int) _v := v; _n := n; end constructor;
  public method GetEnumerator(): owned IEnumerator<string>
    return new SEn(_v, _n);
  end GetEnumerator;
  destructor
    Console.WriteLine("dispose " + _v);
  end destructor;
end SGen;

public class H
  public S: string := "";
  public constructor() end constructor;
end H;

public class Program
  public static method Main(): int
    var s := new SGen("decl", 1).First();
    Console.WriteLine("after decl " + s);
    s := new SGen("assign", 1).First();
    Console.WriteLine("after assign " + s);
    using var h := new H();
    h.S := new SGen("field", 1).First();
    Console.WriteLine("after field " + h.S);
    Console.WriteLine(new SGen("expr", 1).First());
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
