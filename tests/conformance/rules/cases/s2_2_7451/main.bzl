//! case: s2_2_7451
//! doc: spec
//! section: 2.2
//! title: an arity twin pair from two modules is usable side by side: constructors, statics, aliases, is-tests
//! rule: a non-generic `Counter` and the always-available `Counter<K>` are two names, neither colliding with nor shadowing the other
//! cites: 2.8.3
//! expect: run
//! output: A=107 B=5 A2=108 B2=11
//!   TA=107 TB=5 TBs=5
//!   Fa=101 Fb=5 Sub=5
//!   al=101 bl=5 counts=4
//!   is: True False False True False
//!   made=103,5
//! issue: 10463
//! notes: the two Box types differ by module AND by arity; multi-module (LibA, LibB, Mid, then the case). Spec-decided by 2.2 and 2.8.3 rule 3; the issue's own single-module twin repro is not buildable on this tree, so this is the cross-module shape of #10463. Harvested from the rev-m34 review (full)
module App;
import Mid;
import LibA;
import LibB as LB;
type BA := LibA.Box;
type BB := LB.Box<int>;
public class Q
  public static method Main(): int
    using var a := new LibA.Box(7);
    using var b := new LB.Box<int>(9);
    using var a2 := LibA.Box.Make(8);
    var b2n := LB.Box<int>.Id(10);
    using var p := new Mid.P();
    using var s := new Mid.Sub();
    using var bs := new LB.Box<string>("hi");
    using var al: BA := new BA(1);
    using var bl: BB := new BB(2);
    Console.WriteLine($"A={a.Val()} B={b.Val()} A2={a2.Val()} B2={b2n}");
    Console.WriteLine($"TA={Mid.P.TakeA(a)} TB={Mid.P.TakeB(b)} TBs={Mid.P.TakeBs(bs)}");
    Console.WriteLine($"Fa={Mid.P.TakeA(p.Fa)} Fb={Mid.P.TakeB(p.Fb)} Sub={Mid.P.TakeB(s)}");
    Console.WriteLine($"al={al.Val()} bl={bl.Val()} counts={LibA.Box.Count}");
    var oa: Object := a;
    var ob: Object := b;
    Console.WriteLine($"is: {oa is LibA.Box} {oa is LB.Box<int>} {ob is LibA.Box} {ob is LB.Box<int>} {ob is LB.Box<string>}");
    using var ma := Mid.P.MakeA(3);
    using var mb := Mid.P.MakeB(4);
    Console.WriteLine($"made={ma.Val()},{mb.Val()}");
    return 0;
  end Main;
end Q;
