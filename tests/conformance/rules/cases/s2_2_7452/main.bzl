//! case: s2_2_7452
//! doc: spec
//! section: 2.2
//! title: arity twin interfaces and classes from two modules select the right overload and is-test
//! rule: a non-generic `Counter` and the always-available `Counter<K>` are two names, neither colliding with nor shadowing the other
//! cites: 2.8.3
//! expect: run
//! output: 111 25
//!   101 201 102 203
//!   True False False True True
//! issue: 10463
//! notes: the two Box types differ by module AND by arity; multi-module (LibA, LibB, Mid, then the case). Spec-decided by 2.2 and 2.8.3 rule 3; the issue's own single-module twin repro is not buildable on this tree, so this is the cross-module shape of #10463. Harvested from the rev-m34 review (iface)
module App;
import Mid;
import LibA;
import LibB;
public class Q
  public static method Main(): int
    using var a := new LibA.Box(1);
    using var b := new LibB.Box<int>(1);
    using var x := new Mid.Both();
    using var y := new Mid.OnlyA();
    using var z := new Mid.OnlyB();
    Console.WriteLine($"{Mid.P.Take(a)} {Mid.P.Take(b)}");
    var ia: LibA.IFoo := x;
    var ib: LibB.IFoo<int> := x;
    Console.WriteLine($"{Mid.P.TakeI(ia)} {Mid.P.TakeI(ib)} {Mid.P.TakeI(y)} {Mid.P.TakeI(z)}");
    var ox: Object := y;
    var oz: Object := z;
    Console.WriteLine($"{ox is LibA.IFoo} {ox is LibB.IFoo<int>} {oz is LibA.IFoo} {oz is LibB.IFoo<int>} {x is LibA.IFoo}");
    return 0;
  end Main;
end Q;
