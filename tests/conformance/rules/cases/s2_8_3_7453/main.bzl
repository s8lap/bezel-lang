//! case: s2_8_3_7453
//! doc: spec
//! section: 2.8.3
//! title: a LibB.Box<int> passed where LibA.Box is expected is rejected
//! rule: Two modules each declaring a public type of the same name declare two unrelated types
//! cites: 2.2, 5.1
//! expect: reject
//! diagnostic: not implicitly convertible
//! issue: 10463
//! notes: the two Box types differ by module AND by arity; multi-module (LibA, LibB, Mid, then the case). Spec-decided by 2.2 and 2.8.3 rule 3; the issue's own single-module twin repro is not buildable on this tree, so this is the cross-module shape of #10463. Harvested from the rev-m34 review (neg2)
module App;
import Mid;
import LibA;
import LibB;
public class Q
  public static method Main(): int
    using var b := new LibB.Box<int>(1);
    return Mid.P.TakeA(b);
  end Main;
end Q;
