//! case: s22_3_9602
//! doc: spec
//! section: 22.3
//! title: an out argument over a type parameter's indexer calls no getter and sets once
//! rule: for `ref`, the getter is called once to produce the callee's slot value (for `out` no
//!   getter call occurs); on **normal return** the setter is called once with the slot's
//!   final value.
//! cites: 22.3, 14.2, 17.6
//! expect: run
//! output: 7
//!   0
//!   1
//! notes: Harvested from rev-m89 (s22_3_cand_tparam_indexer_out; #10545). Counters are read into g
//!   before h[0] so the getter call of the read does not disturb them.
module Conf;
// trace: b.Put() evaluates Program.Put(out this.V[0]): out means no getter call (Gets stays 0);
//   the callee writes 7; on normal return the setter is called once with 7 (Sets := 1, _v :=
//   7). g := h.Gets = 0. Main prints h[0] = 7 (getter returns _v), then g = 0, then h.Sets = 1.
public interface IBox
  property [i: int]: int;
end IBox;
public class Holder: IBox
  public Gets: int := 0;
  public Sets: int := 0;
  private _v: int := 10;
  public constructor() end constructor;
  public property [i: int]: int
    get => do this.Gets := this.Gets + 1; return _v; end;
    set => do this.Sets := this.Sets + 1; _v := value; end;
  end;
end Holder;
public class Box<T> where T: IBox
  public V: T;
  public constructor(v: T) this.V := v; end constructor;
  public method Put(): int
    Program.Put(out this.V[0]);
    return 0;
  end Put;
end Box;
public class Program
  public static method Put(out x: int) x := 7; end Put;
  public static method Main(): int
    using var h := new Holder();
    using var b := new Box<Holder>(h);
    _ := b.Put();
    var g := h.Gets;
    Console.WriteLine(h[0]);
    Console.WriteLine(g);
    Console.WriteLine(h.Sets);
    return 0;
  end Main;
end Program;
