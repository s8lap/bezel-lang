//! case: s28_3_8801
//! doc: spec
//! section: 28.3
//! title: a function-typed property read stored into a function-typed field
//!   is admitted
//! rule: A function value read from a field, a collection, a property or an
//!   indexer, or **narrowed from `Object`**
//! cites: 28.3, 2.8.2
//! expect: run
//! stdout: 101
//! issue: 9300
//! notes: Harvested from the rev-m15 review (corpus-candidates,
//!   9300_same_module_fn_prop_read_store).
module Conf;
// trace: A function value read from a property carries the empty set (28.3.8 clause 5), so storing it in the function-typed field h is admitted (a capture-free or empty-set value is allowed at a function-typed holder). b.F returns _f = x + 100; hd.h(1) = 101.

public class Holder
  public h: (int) -> int := lambda(x: int) => x;
  public constructor()
  end constructor;
end Holder;
public class Base
  private _f: (int) -> int := lambda(x: int) => x + 100;
  public property F: (int) -> int
    get => do return _f; end;
  end F;
  public constructor()
  end constructor;
end Base;
public class Program
  public static method Main()
    var b: Base := new Base();
    var hd := new Holder();
    hd.h := b.F;
    Console.WriteLine(hd.h(1).ToString());
  end Main;
end Program;
