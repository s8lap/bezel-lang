//! case: s12_1_9700
//! doc: spec
//! section: 12.1
//! title: a read through a base-typed reference to a base instance reaches the base's own virtual member
//! rule: To override a virtual member in a derived class, mark the matching member `override`.
//! cites: 12.1, 12.2, 14.1, 28.3
//! expect: run
//! stdout: 690
//! notes: Harvested from the #10641/#10645 review (r46-rev-typeparam-member, probe mut_9703_base_read). The pair with
//!   s14_1_9703 reads the same base-typed receiver with and without the override in the runtime chain, and the two
//!   outputs differ — 690 here, 890 there — so the read follows the runtime type. This is an independent discriminator,
//!   not a twin: it pins its own observable, and its mutant is s14_1_9703's program.
module Conf;
// trace: `B<string>` is the instantiation of the generic class B with string substituted for its type parameter (14.1),
// and its P is a `string` property. The receiver is typed B<string> and holds a B<string> instance, so the member
// selected by the receiver's static type is B's own P, and the selected member dispatches per its own virtual-ness
// (12.2) — P is marked `virtual` (12.1), but the runtime type is B itself and carries no override, so B's own body
// runs and returns `_v`, the first constructor argument. The loop runs 200 times over the strings `w0` .. `w199`: ten of
// length 2, ninety of length 3 and a hundred of length 4, and the read adds each string's length, so `t` is 20 + 270 +
// 400 = 690. The mutant — the same program with the receiver holding a K<string>, whose P overrides B's and returns the
// longer second argument — prints 890, so the case discriminates the dispatch. Each iteration's box is owned by `d` and
// discharged by the `using` (28.3).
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
      using var d := new B<string>(s);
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
