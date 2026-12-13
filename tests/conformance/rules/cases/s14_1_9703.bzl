//! case: s14_1_9703
//! doc: spec
//! section: 14.1
//! title: an inherited T-typed property read through a base-typed reference dispatches to the override
//! rule: An **instantiation** of a generic declaration is the constructed type or constructed member
//!   obtained by substituting type arguments for its type parameters
//! cites: 12.1, 14.1, 28.3
//! expect: run
//! stdout: 890
//! notes: Harvested from the #10641/#10645 review (r46-rev-typeparam-member, probe U2_inherited_t_getter_through_this).
module Conf;
// trace: `new K<string>(s, s + "X")` forms the instantiation K<string>: substituting string for the type parameter makes the inherited `P` a `string` property (14.1). `P` is virtual and K<string> overrides it, so a read through the base-typed reference dispatches to the override (12.1), and the override returns the override's own field `_u` — the second argument — while the base's `P` returns `_v`, the first. The two differ, so the read discriminates the dispatch: a read that reached the base would report 690 and the dispatching read reports 890. The loop runs 200 times over the strings `w0` .. `w199`: ten of length 2, ninety of length 3 and a hundred of length 4, and each `s + "X"` is one character longer, so `t` is 30 + 360 + 500 = 890. Each iteration's box is owned by `d` and discharged by the `using` (28.3).
public class B<T>
  protected _v: T;
  public constructor(v: T) _v := v; end constructor;
  public virtual property P: T => _v;
end B;
public class K<T>: B<T>
  private _u: T;
  public constructor(v: T, u: T) base(v); _u := u; end constructor;
  public override property P: T
    get => _u;
  end P;
end K;
public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0..<200 do
      var s := "w" + i.ToString();
      using var d := new K<string>(s, s + "X");
      var b: B<string> := d;
      var r := b?.P;
      if r is not null then
        t := t + r.Length;
      end if;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
