//! case: s22_3_9601
//! doc: spec
//! section: 22.3
//! title: a ref argument over a type parameter's indexer reads once and writes back once
//! rule: for `ref`, the getter is called once to produce the callee's slot value (for `out` no
//!   getter call occurs); on **normal return** the setter is called once with the slot's
//!   final value.
//! cites: 22.3, 14.2, 17.6
//! expect: run
//! output: 13
//!   1
//!   1
//! notes: Harvested from rev-m89 (s22_3_cand_tparam_indexer_ref; #10545). In a generic body the
//!   type parameter's surface includes its bound's indexer (section 14.2).
module Conf;
// trace: b.Bump() evaluates Program.Inc(ref this.V[2]) with V: Holder. Getter called once with i
//   := 2 returns _v + 2 = 12 (Gets := 1); Inc makes it 13; setter called once with 13 (Sets :=
//   1, _v := 13). Main prints h[0] = 13 (getter returns _v + 0; Gets becomes 2), then h.Gets -
//   1 = 2 - 1 = 1, then h.Sets = 1.
public interface IBox
  property [i: int]: int;
end IBox;
public class Holder: IBox
  public Gets: int := 0;
  public Sets: int := 0;
  private _v: int := 10;
  public constructor() end constructor;
  public property [i: int]: int
    get => do this.Gets := this.Gets + 1; return _v + i; end;
    set => do this.Sets := this.Sets + 1; _v := value; end;
  end;
end Holder;
public class Box<T> where T: IBox
  public V: T;
  public constructor(v: T) this.V := v; end constructor;
  public method Bump(): int
    Program.Inc(ref this.V[2]);
    return 0;
  end Bump;
end Box;
public class Program
  public static method Inc(ref x: int) x := x + 1; end Inc;
  public static method Main(): int
    using var h := new Holder();
    using var b := new Box<Holder>(h);
    _ := b.Bump();
    Console.WriteLine(h[0]);
    Console.WriteLine(h.Gets - 1);
    Console.WriteLine(h.Sets);
    return 0;
  end Main;
end Program;
