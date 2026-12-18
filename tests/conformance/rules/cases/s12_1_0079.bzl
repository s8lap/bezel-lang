//! case: s12_1_0079
//! doc: spec
//! section: 12.1
//! title: a widened override at the bottom of a three-level chain is the interface witness
//! rule: an override may declare a parameter as `T?` where the overridden member declares `T`
//! cites: 12.1, 11.2, 22.6
//! expect: run
//! output: leaf
//!   done
//! notes: Harvested from rev-m36 (#10705, fix on r30-c1): VBase.M(long), Mid override M(long), Leaf
//!   override M(long?) widening; C: Leaf, IW.
module Conf;

public interface IW
  method M(x: long);
end IW;

public class VBase
  public virtual method M(x: long) Console.WriteLine("base"); end M;
end VBase;

public class Mid: VBase
  public override method M(x: long) Console.WriteLine("mid"); end M;
end Mid;

public class Leaf: Mid
  public override method M(x: long?) Console.WriteLine("leaf"); end M;
end Leaf;

public class C: Leaf, IW
end C;

public class Program
  public static method Main(): int
    var i: IW := new C();
    i.M(5);
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
